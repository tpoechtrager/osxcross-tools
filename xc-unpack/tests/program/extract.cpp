/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

// "xc-unpack x": the trees that every format gives, the hostile archives,
// the target directory, the limits and the failures in the middle. The
// expectations are in tests/scripts/fixtures/extract.py; the result is read
// with lstat, readlink and reads, never through a link.

#include <cerrno>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "extract/extractor.h"
#include "extract/names.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

#ifdef _WIN32

TEST("x is not supported on Windows") {
  const harness::Result result = harness::runTool(
      {"x", harness::dataFile("x-cpio-newc.in"), "-C",
       ut::tmpDir() + "/target"});
  CHECK_EQ(result.status, 4);
  CHECK_CONTAINS(result.err, "not supported on Windows");
}

#else

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

using harness::Result;

struct Row {
  Row() : permission(0), size(0), mtime(0) {}

  std::string kind;
  unsigned permission;
  uint64_t size;
  std::string data; // "sha256:<hex>", or the target of a link
  std::string sha1; // of a file
  int64_t mtime;
};

typedef std::map<std::string, Row> Tree;

// A path of a .x file, which has \xNN and \\ for control characters and
// backslashes.
std::string unescape(const std::string &text) {
  std::string result;

  for (size_t i = 0; i < text.size(); i++) {
    if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == '\\') {
      result += '\\';
      i++;
    } else if (text[i] == '\\' && i + 3 < text.size() + 0 &&
               text[i + 1] == 'x') {
      result += static_cast<char>(strtol(text.substr(i + 2, 2).c_str(),
                                         nullptr, 16));
      i += 3;
    } else {
      result += text[i];
    }
  }

  return result;
}

unsigned currentUmask() {
  const mode_t mask = umask(0);
  umask(mask);
  return mask;
}

// Reads what is below 'root' with lstat. A directory without access is
// given access first (its mode is kept in the row).
void readTree(const std::string &root, const std::string &prefix, Tree &tree,
              std::string &problems) {
  std::vector<platform::DirectoryEntry> entries;
  const std::string dir = prefix.empty() ? root : root + "/" + prefix;

  if (!platform::listDirectory(dir, entries)) {
    problems += "cannot list " + dir + "; ";
    return;
  }

  for (const platform::DirectoryEntry &entry : entries) {
    const std::string path =
        prefix.empty() ? entry.name : prefix + "/" + entry.name;
    const std::string full = root + "/" + path;
    platform::FileInfo info;

    if (!platform::getFileInfo(full, false, info)) {
      problems += "cannot examine " + path + "; ";
      continue;
    }

    Row row;
    row.permission = info.mode & 07777;
    row.size = info.size;
    row.mtime = info.modificationTime / 1000000000;

    if (info.type == platform::FILE_DIRECTORY) {
      row.kind = "dir";
      row.size = 0;
      tree[path] = row;

      if ((info.mode & 0700) != 0700)
        chmod(full.c_str(), (info.mode | 0700) & 07777);

      readTree(root, path, tree, problems);
    } else if (info.type == platform::FILE_SYMLINK) {
      row.kind = "symlink";
      row.size = 0;
      platform::readLink(full, row.data);
      tree[path] = row;
    } else if (info.type == platform::FILE_REGULAR) {
      row.kind = "file";

      if ((info.mode & 0400) == 0)
        chmod(full.c_str(), info.mode | 0400);

      std::string content;

      if (!ut::readFile(full, content))
        problems += "cannot read " + path + "; ";

      row.data = "sha256:" + harness::sha256Hex(content);
      row.sha1 = "sha1:" + harness::sha1Hex(content);
      tree[path] = row;
    } else {
      row.kind = "other";
      tree[path] = row;
    }
  }
}

struct Expectation {
  Expectation() : status(0) {}

  int status;
  std::string error;
  std::vector<std::string> args;
  std::vector<std::string> options;
  std::vector<std::vector<std::string> > rows;
};

Expectation readExpectation(const std::string &name) {
  Expectation expectation;

  for (const std::string &line :
       harness::splitLines(harness::readData(name + ".x"))) {
    const std::vector<std::string> fields = harness::splitTabs(line);

    if (fields.empty())
      continue;

    if (fields[0] == "status")
      expectation.status = atoi(fields[1].c_str());
    else if (fields[0] == "error")
      expectation.error = fields[1];
    else if (fields[0] == "args")
      expectation.args.assign(fields.begin() + 1, fields.end());
    else if (fields[0] == "options")
      expectation.options.assign(fields.begin() + 1, fields.end());
    else if (fields[0] == "T")
      expectation.rows.push_back(fields);
  }

  return expectation;
}

// What is different between the tree and the expectation, as text.
std::string compareTree(const Tree &tree,
                        const std::vector<std::vector<std::string> > &rows) {
  std::string problems;
  const unsigned mask = currentUmask();
  const int64_t now = time(nullptr);
  std::map<std::string, bool> expected;

  for (const std::vector<std::string> &fields : rows) {
    const std::string path = unescape(fields[1]);
    expected[path] = true;
    const Tree::const_iterator it = tree.find(path);

    if (it == tree.end()) {
      problems += "missing " + path + "; ";
      continue;
    }

    const Row &row = it->second;

    if (row.kind != fields[2]) {
      problems += path + " is a " + row.kind + "; ";
      continue;
    }

    if (fields[3] != "-") {
      const unsigned want = static_cast<unsigned>(
          strtoul(fields[3].c_str(), nullptr, 8)) & ~mask;

      if (row.permission != want)
        problems += path + " has the mode " + std::to_string(row.permission) +
                    " (octal digits not shown), expected " +
                    std::to_string(want) + "; ";
    }

    if (row.kind == "file" && std::to_string(row.size) != fields[4])
      problems += path + " has the size " + std::to_string(row.size) + "; ";

    const std::string data =
        row.kind == "symlink" ? unescape(fields[5]) : fields[5];

    // The model of an HFS+ volume has the SHA-1 of the files.
    const std::string &have =
        data.compare(0, 5, "sha1:") == 0 ? row.sha1 : row.data;

    if (row.kind != "dir" && have != data)
      problems += path + " has the data " + have + "; ";

    if (fields[6] == "-") {
      if (row.mtime < now - 3600 || row.mtime > now + 3600)
        problems += path + " has the time " + std::to_string(row.mtime) +
                    ", expected about now; ";
    } else if (fields[6] != "?" &&
               std::to_string(row.mtime) != fields[6]) {
      problems += path + " has the time " + std::to_string(row.mtime) +
                  ", expected " + fields[6] + "; ";
    }
  }

  for (const std::pair<const std::string, Row> &item : tree) {
    if (expected.find(item.first) == expected.end())
      problems += "extra " + item.first + "; ";
  }

  return problems;
}

// Files outside the target that a hostile archive might want.
struct Sentinels {
  std::string work;
  std::string target;

  void make(const std::string &name) {
    work = ut::tmpDir() + "/" + name;
    target = work + "/target";
    ut::removeAll(work);
    REQUIRE(ut::makeDirs(work + "/outside"));
    REQUIRE(ut::writeFile(work + "/sentinel", "sentinel", 0644));
    REQUIRE(ut::writeFile(work + "/outside/victim", "victim", 0644));
    before = snapshot();
  }

  // What the files and directories around the target look like.
  std::string snapshot() const {
    std::string text;

    for (const char *path : {"/sentinel", "/outside/victim", "/outside"}) {
      struct stat st;

      if (lstat((work + path).c_str(), &st) != 0) {
        text += std::string(path) + " is gone; ";
        continue;
      }

      text += std::string(path) + " " + std::to_string(st.st_ino) + " " +
              std::to_string(st.st_mode) + " " + std::to_string(st.st_size) +
              " " + std::to_string(st.st_mtime) + " ";
    }

    std::vector<platform::DirectoryEntry> entries;
    platform::listDirectory(work, entries);

    for (const platform::DirectoryEntry &entry : entries) {
      if (entry.name != "target")
        text += entry.name + ",";
    }

    entries.clear();
    platform::listDirectory(work + "/outside", entries);

    for (const platform::DirectoryEntry &entry : entries)
      text += entry.name + ",";

    std::string content;
    ut::readFile(work + "/sentinel", content);
    text += content;
    ut::readFile(work + "/outside/victim", content);
    return text + content;
  }

  std::string before;
};

Result runX(const std::string &archive, const std::string &target,
            const std::vector<std::string> &options,
            const std::vector<std::string> &paths) {
  std::vector<std::string> args = {"x", archive, "-C", target};
  args.insert(args.end(), options.begin(), options.end());

  if (!paths.empty()) {
    args.push_back("--");
    args.insert(args.end(), paths.begin(), paths.end());
  }

  return harness::runTool(args);
}

// Runs a case and compares the status, the message and the tree. Returns
// the differences.
std::string runCase(const std::string &name, Sentinels &sentinels) {
  const Expectation expectation = readExpectation(name);
  sentinels.make(name);
  const Result result =
      runX(harness::dataFile(name + ".in"), sentinels.target,
           expectation.options, expectation.args);
  std::string problems;

  if (result.status != expectation.status)
    problems += "status " + std::to_string(result.status) + ", expected " +
                std::to_string(expectation.status) + " (" + result.err +
                "); ";

  if (!expectation.error.empty() &&
      result.err.find(expectation.error) == std::string::npos)
    problems += "the message '" + result.err + "' lacks '" +
                expectation.error + "'; ";

  Tree tree;
  struct stat st;

  if (lstat(sentinels.target.c_str(), &st) == 0)
    readTree(sentinels.target, "", tree, problems);

  problems += compareTree(tree, expectation.rows);

  if (sentinels.snapshot() != sentinels.before)
    problems += "something outside the target changed: " +
                sentinels.snapshot() + " instead of " + sentinels.before +
                "; ";

  if (access("/xc-unpack-test-absolute", F_OK) == 0)
    problems += "an absolute name was written; ";

  return problems;
}

std::vector<std::string> caseNames(const char *prefix) {
  std::vector<std::string> names;

  for (const std::string &line :
       harness::splitLines(harness::readData("x-cases.list"))) {
    if (line.compare(0, strlen(prefix), prefix) == 0)
      names.push_back(line);
  }

  return names;
}

} // unnamed namespace

TEST("x gives the tree of the model for every format") {
  const std::vector<std::string> names = caseNames("x-");
  CHECK(names.size() > 15);

  for (const std::string &name : names) {
    Sentinels sentinels;
    CHECK_EQ(name + ": " + runCase(name, sentinels), name + ": ");
  }
}

TEST("x refuses hostile archives and leaves what is outside alone") {
  const std::vector<std::string> names = caseNames("h-");
  CHECK(names.size() > 40);

  for (const std::string &name : names) {
    if (name == "h-case" || name == "h-case-dir" || name == "h-unicode")
      continue;

    Sentinels sentinels;
    CHECK_EQ(name + ": " + runCase(name, sentinels), name + ": ");
  }
}

TEST("x never overwrites a name that the file system treats as the same") {
  // On a file system that distinguishes the names both files are there; on
  // another one the second is refused. The first must stay in any case.
  struct Case {
    const char *name;
    const char *first;
    const char *second;
    const char *firstPath;
    const char *secondPath;
  };

  const Case cases[] = {
      {"h-case", "upper", "lower", "Foo", "foo"},
      {"h-case-dir", "upper", "lower", "Dir/one", "dir/two"},
      {"h-unicode", "composed", "decomposed", "\xc3\xa9", "e\xcc\x81"}};

  for (const Case &item : cases) {
    Sentinels sentinels;
    sentinels.make(item.name);
    const Result result = runX(harness::dataFile(std::string(item.name) +
                                                 ".in"),
                               sentinels.target, {}, {});
    std::string content;
    REQUIRE(ut::readFile(sentinels.target + "/" + item.firstPath, content));
    CHECK_EQ(std::string(item.name) + ": " + content,
             std::string(item.name) + ": " + item.first);

    if (result.status == 0) {
      REQUIRE(ut::readFile(sentinels.target + "/" + item.secondPath,
                           content));
      CHECK_EQ(content, item.second);
    } else {
      CHECK_EQ(result.status, 1);
      CHECK_CONTAINS(result.err, "collides");
    }

    CHECK_EQ(sentinels.snapshot(), sentinels.before);
  }
}

TEST("x takes only a new or an empty directory as the target") {
  const std::string archive = harness::dataFile("x-cpio-newc.in");
  const std::string work = ut::tmpDir() + "/targets";
  ut::removeAll(work);
  REQUIRE(ut::makeDirs(work));

  // Not empty.
  REQUIRE(ut::writeFile(work + "/full/keep", "keep", 0644));
  Result result = runX(archive, work + "/full", {}, {});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "is not empty");
  std::string content;
  REQUIRE(ut::readFile(work + "/full/keep", content));
  CHECK_EQ(content, "keep");
  std::vector<platform::DirectoryEntry> entries;
  REQUIRE(platform::listDirectory(work + "/full", entries));
  CHECK_EQ(entries.size(), 1u);

  // A file, a link to a directory and a dangling link.
  REQUIRE(ut::writeFile(work + "/file", "file", 0644));
  result = runX(archive, work + "/file", {}, {});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "not a directory");
  REQUIRE(ut::makeDirs(work + "/real"));
  REQUIRE(ut::makeSymlink("real", work + "/link"));
  result = runX(archive, work + "/link", {}, {});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "symbolic link");
  REQUIRE(ut::makeSymlink("absent", work + "/dangling"));
  result = runX(archive, work + "/dangling", {}, {});
  CHECK_EQ(result.status, 1);
  CHECK(!ut::pathExists(work + "/absent"));
  entries.clear();
  REQUIRE(platform::listDirectory(work + "/real", entries));
  CHECK(entries.empty());

  // The parent does not exist.
  result = runX(archive, work + "/no/such/parent", {}, {});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "cannot create");
  CHECK(!ut::pathExists(work + "/no"));

  // An empty directory keeps its mode: the root of the archive is not
  // applied to it.
  REQUIRE(ut::makeDirs(work + "/empty"));
  REQUIRE(chmod((work + "/empty").c_str(), 0711) == 0);
  result = runX(archive, work + "/empty", {}, {});
  CHECK_EQ(result.status, 0);
  struct stat st;
  REQUIRE(stat((work + "/empty").c_str(), &st) == 0);
  CHECK_EQ(static_cast<unsigned>(st.st_mode & 07777), 0711u);
  CHECK(ut::pathExists(work + "/empty/big.bin"));

  // A new directory is made.
  result = runX(archive, work + "/new", {}, {});
  CHECK_EQ(result.status, 0);
  CHECK(ut::pathExists(work + "/new/d/a.txt"));

  // Relative to the current directory, and the same target twice.
  result = runX(archive, work + "/new", {}, {});
  CHECK_EQ(result.status, 1);
}

TEST("x does not change the archive and leaves no descriptor open") {
  const std::string archive = ut::tmpDir() + "/input.cpio";
  std::string data = harness::readData("x-cpio-newc.in");
  REQUIRE(ut::writeFile(archive, data, 0644));
  int before = 0;

  for (int i = 0; i < 256; i++)
    before += fcntl(i, F_GETFD) != -1;

  Result result = runX(archive, ut::tmpDir() + "/out", {}, {});
  CHECK_EQ(result.status, 0);
  result = runX(archive, ut::tmpDir() + "/out2", {}, {"nope"});
  CHECK_EQ(result.status, 1);
  int after = 0;

  for (int i = 0; i < 256; i++)
    after += fcntl(i, F_GETFD) != -1;

  CHECK_EQ(after, before);
  std::string again;
  REQUIRE(ut::readFile(archive, again));
  CHECK(again == data);
}

TEST("x checks its options") {
  const std::string archive = harness::dataFile("x-cpio-newc.in");
  const std::string target = ut::tmpDir() + "/t";
  Result result = harness::runTool({"x", archive});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "-C");
  result = harness::runTool({"x", archive, "-C"});
  CHECK_EQ(result.status, 1);
  result = harness::runTool({"ls", archive, "-C", target});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "only for x");
  result = harness::runTool({"x", archive, "-C", target, "--max-size", "x"});
  CHECK_EQ(result.status, 1);
  result = harness::runTool({"x", archive, "-C", target, "--max-size",
                             "99999999999999999999"});
  CHECK_EQ(result.status, 1);
  result = harness::runTool({"cat", archive, "--max-size", "5"});
  CHECK_EQ(result.status, 1);
  result = harness::runTool({"x", "-C", target});
  CHECK_EQ(result.status, 1);
  // A bad path is refused before anything is read.
  result = runX(archive, target, {}, {"../x"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "'..'");
  CHECK(!ut::pathExists(target));
  result = runX(archive, target, {}, {"/abs"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "absolute");
  // The root selects everything.
  result = runX(archive, target, {}, {"."});
  CHECK_EQ(result.status, 0);
  CHECK(ut::pathExists(target + "/d/a.txt"));
}

TEST("x counts every copy of a hard link against --max-size") {
  // Two links of 500 bytes: 1000 bytes in the target.
  const std::string odc = harness::dataFile("x-cpio-odc-links.in");
  const std::string newc = harness::dataFile("x-cpio-newc-links.in");
  const std::string xar = harness::dataFile("x-xar-hardlinks.in");
  const std::string work = ut::tmpDir() + "/limit";
  int number = 0;

  for (const std::string &archive : {odc, newc}) {
    Result result = runX(archive, work + std::to_string(number++),
                         {"--max-size", "999"}, {});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "--max-size");
    result = runX(archive, work + std::to_string(number++),
                  {"--max-size", "1000"}, {});
    CHECK_EQ(result.status, 0);
  }

  Result result = runX(xar, work + std::to_string(number++),
                       {"--max-size", "999"}, {});
  CHECK_EQ(result.status, 1);
  result = runX(xar, work + std::to_string(number++), {"--max-size", "1000"},
                {});
  CHECK_EQ(result.status, 0);
}

TEST("x refuses what is not an archive, and xz and bzip2 streams") {
  const std::string target = ut::tmpDir() + "/plain";
  Result result = runX(harness::dataFile("pbzx.in"), target, {}, {});
  CHECK_EQ(result.status, 4);
  CHECK_CONTAINS(result.err, "'cat'");
  result = runX(harness::dataFile("gzip.in"), target, {}, {});
  CHECK_EQ(result.status, 4);
  CHECK_CONTAINS(result.err, "'cat'");
  result = runX(harness::dataFile("xz.in"), target, {}, {});
  CHECK_EQ(result.status, 4);
  result = runX(harness::dataFile("unknown.in"), target, {}, {});
  CHECK_EQ(result.status, 3);
  CHECK(!ut::pathExists(target));
}

TEST("x tells what was written, with a progress line only on a terminal") {
  const std::string archive = harness::dataFile("x-cpio-newc.in");
  const std::string summary =
      "Extracted 6 files, 1 directories, 1 symbolic links (73.0 kB) in ";
  Result result = runX(archive, ut::tmpDir() + "/quiet", {}, {});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, summary);
  CHECK_CONTAINS(result.err, "were not set");
  CHECK(result.err.find('\r') == std::string::npos);
  CHECK(result.err.find("Extracting") == std::string::npos);

  result = harness::runTool(
      {"x", archive, "-C", ut::tmpDir() + "/terminal"}, true);
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "\r\x1b[2KExtracting: ");
  // The progress line is removed before the summary.
  CHECK_CONTAINS(result.err, "\r\x1b[2K" + summary);

  // After a failure the summary needs -v.
  result = runX(archive, ut::tmpDir() + "/quiet", {}, {});
  CHECK(result.status != 0);
  CHECK(result.err.find("Extracted") == std::string::npos);
}

namespace {

// The extractor with small limits, fed by hand.
struct Rig {
  explicit Rig(const std::string &name, const extract::Limits &limits,
               const std::vector<std::string> &selection =
                   std::vector<std::string>())
      : path(ut::tmpDir() + "/" + name) {
    ut::removeAll(path);
    REQUIRE(ut::makeDirs(path));
    REQUIRE(root.openRoot(path));
    extractor.reset(new extract::Extractor(root, limits, selection));
  }

  std::string path;
  platform::Directory root;
  std::unique_ptr<extract::Extractor> extractor;
};

extract::Entry file(const std::string &path, uint64_t size = 0) {
  extract::Entry entry;
  entry.path = path;
  entry.type = extract::Entry::FILE;
  entry.size = size;
  return entry;
}

} // unnamed namespace

TEST("the extractor limits entries, depth and what it keeps") {
  std::string error;
  bool selected = false;
  extract::Limits limits;
  limits.maxEntries = 100;
  limits.maxDepth = 5;
  limits.maxRetainedBytes = 2000;
  limits.maxLinkTarget = 10;
  Rig rig("limits", limits);
  extract::Extractor &x = *rig.extractor;

  // A flood of empty entries.
  for (int i = 0; i < 100; i++)
    REQUIRE(x.scan(file("f" + std::to_string(i)), selected, error));

  CHECK(!x.scan(file("one-more"), selected, error));
  CHECK_CONTAINS(error, "more than 100 entries");

  // Depth.
  Rig deep("limits-depth", limits);
  CHECK(deep.extractor->scan(file("a/b/c/d/e"), selected, error));
  CHECK(!deep.extractor->scan(file("a/b/c/d/e/f"), selected, error));
  CHECK_CONTAINS(error, "deeper than");

  // The target of a link.
  Rig links("limits-link", limits);
  extract::Entry link = file("l");
  link.type = extract::Entry::SYMLINK;
  link.link = "0123456789";
  CHECK(links.extractor->makeSymlink(link, error));
  link.link = "01234567890";
  CHECK(!links.extractor->makeSymlink(link, error));
  CHECK_CONTAINS(error, "too long");

  // Names and targets that are kept in memory are counted.
  Rig kept("limits-kept", limits);
  bool failed = false;

  for (int i = 0; i < 100 && !failed; i++) {
    link.link = "x";
    link.path = "link-" + std::to_string(i);
    failed = !kept.extractor->makeSymlink(link, error);
  }

  CHECK(failed);
  CHECK_CONTAINS(error, "too many directories and symbolic links");
}

TEST("the extractor limits the bytes and counts the copies") {
  std::string error;
  extract::Limits limits;
  limits.maxBytes = 100;
  Rig rig("limits-bytes", limits);
  extract::Extractor &x = *rig.extractor;
  std::vector<uint8_t> data(60, 'x');
  REQUIRE(x.beginFile(file("a", 60), true, std::vector<extract::Entry>(),
                      error));
  REQUIRE(x.write(data.data(), data.size(), error));
  REQUIRE(x.endFile(error));
  // 60 + 60 is more than 100.
  CHECK(!x.beginFile(file("b", 60), true, std::vector<extract::Entry>(),
                     error));
  CHECK_CONTAINS(error, "--max-size");
  // A size that overflows 64 bits when it is multiplied by the copies.
  std::vector<extract::Entry> copies(3, file("c", 0));
  CHECK(!x.beginFile(file("c", UINT64_MAX / 2), true, copies, error));
  // Data beyond the declared size, and less of it.
  Rig more("limits-more", limits);
  REQUIRE(more.extractor->beginFile(file("a", 2), true,
                                    std::vector<extract::Entry>(), error));
  CHECK(!more.extractor->write(data.data(), 3, error));
  CHECK_CONTAINS(error, "more data than its size");
  CHECK(!ut::pathExists(more.path + "/a"));
  Rig less("limits-less", limits);
  REQUIRE(less.extractor->beginFile(file("a", 5), true,
                                    std::vector<extract::Entry>(), error));
  REQUIRE(less.extractor->write(data.data(), 3, error));
  CHECK(!less.extractor->endFile(error));
  CHECK_CONTAINS(error, "less data than its size");
  CHECK(!ut::pathExists(less.path + "/a"));
}

TEST("the extractor removes the file that it was writing") {
  std::string error;
  Rig rig("abandon", extract::Limits());
  std::vector<uint8_t> data(10, 'x');

  {
    extract::Extractor &x = *rig.extractor;
    REQUIRE(x.beginFile(file("done", 10), true,
                        std::vector<extract::Entry>(), error));
    REQUIRE(x.write(data.data(), 10, error));
    REQUIRE(x.endFile(error));
    REQUIRE(x.beginFile(file("sub/partial", 10), true,
                        std::vector<extract::Entry>(), error));
    REQUIRE(x.write(data.data(), 4, error));
    CHECK(ut::pathExists(rig.path + "/sub/partial"));
  }

  rig.extractor.reset();
  CHECK(!ut::pathExists(rig.path + "/sub/partial"));
  CHECK(ut::pathExists(rig.path + "/sub"));
  CHECK(ut::pathExists(rig.path + "/done"));
}

TEST("names and selections are split as the extraction takes them") {
  std::vector<std::string> parts;
  std::string error;
  REQUIRE(extract::splitName("./a/b/", parts, error));
  CHECK_EQ(extract::joinName(parts, parts.size()), "a/b");
  REQUIRE(extract::splitName(".//a", parts, error));
  CHECK_EQ(extract::joinName(parts, parts.size()), "a");
  REQUIRE(extract::splitName(".", parts, error));
  CHECK(parts.empty());
  REQUIRE(extract::splitName("./", parts, error));
  CHECK(parts.empty());
  CHECK(!extract::splitName("/a", parts, error));
  CHECK(!extract::splitName("a/../b", parts, error));
  CHECK(!extract::splitName("a//b", parts, error));
  CHECK(!extract::splitName("a//", parts, error));
  CHECK(!extract::splitName(std::string("a\0b", 3), parts, error));
  CHECK(!extract::splitName("..", parts, error));
  REQUIRE(extract::splitName("a\\b:c", parts, error));
  CHECK_EQ(parts.size(), 1u);
  REQUIRE(extract::splitName(std::string(255, 'x'), parts, error));
  CHECK(!extract::splitName(std::string(256, 'x'), parts, error));
  CHECK(extract::isSelectedBy("a", "a"));
  CHECK(extract::isSelectedBy("a", "a/b"));
  CHECK(!extract::isSelectedBy("a", "ab"));
  CHECK(!extract::isSelectedBy("a/b", "a"));
  CHECK(extract::isSelectedBy("", "anything"));
}

#endif
