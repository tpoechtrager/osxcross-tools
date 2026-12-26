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
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/formats/extract/extractor.h"
#include "common/formats/extract/names.h"
#include "handler/cpio.h"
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
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

using harness::Result;

struct Row {
  Row() : permission(0), size(0), mtime(0), device(0), inode(0) {}

  std::string kind;
  unsigned permission;
  uint64_t size;
  std::string data; // "sha256:<hex>", or the target of a link
  std::string sha1; // of a file
  int64_t mtime;
  uint64_t device, inode;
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
    row.device = info.device;
    row.inode = info.file;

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
  Expectation() : status(0), anyLinks(false) {}

  int status;
  std::string error;
  std::vector<std::string> args;
  std::vector<std::string> options;
  std::vector<std::vector<std::string> > rows;
  // The paths that are one file each, and whether they are not checked.
  std::vector<std::vector<std::string> > links;
  bool anyLinks;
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
    else if (fields[0] == "H")
      expectation.links.push_back(
          std::vector<std::string>(fields.begin() + 1, fields.end()));
    else if (fields[0] == "anylinks")
      expectation.anyLinks = true;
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

// The files that are one, against the H lines: those and no others.
std::string compareLinks(const Tree &tree, const Expectation &expectation) {
  if (expectation.anyLinks)
    return std::string();

  std::map<std::pair<uint64_t, uint64_t>, std::set<std::string> > files;

  for (const std::pair<const std::string, Row> &item : tree) {
    if (item.second.kind == "file")
      files[std::make_pair(item.second.device, item.second.inode)].insert(
          item.first);
  }

  std::set<std::set<std::string> > have, want;

  for (const auto &item : files) {
    if (item.second.size() > 1)
      have.insert(item.second);
  }

  for (const std::vector<std::string> &group : expectation.links) {
    std::set<std::string> paths;

    for (const std::string &path : group)
      paths.insert(unescape(path));

    want.insert(paths);
  }

  if (have == want)
    return std::string();

  std::string text = "the hard links are";

  for (const std::set<std::string> &group : have) {
    text += " {";

    for (const std::string &path : group)
      text += " " + path;

    text += " }";
  }

  return text + ", expected " + std::to_string(want.size()) + " groups; ";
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

  if (lstat(sentinels.target.c_str(), &st) == 0) {
    if (name.find("h-pkg-") == 0 && expectation.status != 0)
      problems += "the destination was created; ";

    readTree(sentinels.target, "", tree, problems);
  }

  problems += compareTree(tree, expectation.rows);
  problems += compareLinks(tree, expectation);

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

TEST("x takes a new directory or an existing one, not a link or a file") {
  const std::string archive = harness::dataFile("x-cpio-newc.in");
  const std::string work = ut::tmpDir() + "/targets";
  ut::removeAll(work);
  REQUIRE(ut::makeDirs(work));

  // One that has content is entered and what is in it stays.
  REQUIRE(ut::writeFile(work + "/full/keep", "keep", 0644));
  Result result = runX(archive, work + "/full", {}, {});
  CHECK_EQ(result.status, 0);
  std::string content;
  REQUIRE(ut::readFile(work + "/full/keep", content));
  CHECK_EQ(content, "keep");
  CHECK(ut::pathExists(work + "/full/d/a.txt"));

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
  std::vector<platform::DirectoryEntry> entries;
  REQUIRE(platform::listDirectory(work + "/real", entries));
  CHECK(entries.empty());

  // The parent does not exist.
  result = runX(archive, work + "/no/such/parent", {}, {});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "cannot create");
  CHECK(!ut::pathExists(work + "/no"));

  // An existing directory keeps its mode: the root of the archive is not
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

  // The same target twice: the names exist now.
  result = runX(archive, work + "/new", {}, {});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "exists; use -f to replace it");
  result = runX(archive, work + "/new", {"-f"}, {});
  CHECK_EQ(result.status, 0);

  // A target that is not created when the archive is refused.
  result = runX(archive, work + "/refused", {}, {"nope"});
  CHECK_EQ(result.status, 1);
  CHECK(!ut::pathExists(work + "/refused"));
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
  Result result = harness::runTool({"x", archive, "-C"});
  CHECK_EQ(result.status, 1);
  result = harness::runTool({"x", archive, "-C", ""});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "-C needs a directory");
  result = harness::runTool({"ls", archive, "-f"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "-f is only for x");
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

TEST("x counts the data of hard links once against --max-size") {
  // Two links of one file of 500 bytes.
  const std::string odc = harness::dataFile("x-cpio-odc-links.in");
  const std::string newc = harness::dataFile("x-cpio-newc-links.in");
  const std::string xar = harness::dataFile("x-xar-hardlinks.in");
  const std::string work = ut::tmpDir() + "/limit";
  int number = 0;

  for (const std::string &archive : {odc, newc}) {
    Result result = runX(archive, work + std::to_string(number++),
                         {"--max-size", "499"}, {});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "--max-size");
    result = runX(archive, work + std::to_string(number++),
                  {"--max-size", "500"}, {});
    CHECK_EQ(result.status, 0);
  }

  const std::string pbzx = harness::dataFile("x-pbzx-newc-links.in");
  Result limited = runX(pbzx, work + std::to_string(number++),
                        {"--max-size", "499"}, {});
  CHECK_EQ(limited.status, 1);
  CHECK_CONTAINS(limited.err, "--max-size");

  Result result = runX(xar, work + std::to_string(number++),
                       {"--max-size", "499"}, {});
  CHECK_EQ(result.status, 1);
  result = runX(xar, work + std::to_string(number++), {"--max-size", "500"},
                {});
  CHECK_EQ(result.status, 0);
}

TEST("x refuses what is not an archive, and xz and bzip2 streams") {
  const std::string target = ut::tmpDir() + "/plain";
  Result result = runX(harness::dataFile("pbzx-text.in"), target, {}, {});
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
  explicit Rig(const std::string &name, const unpack::Limits &limits,
               const std::vector<std::string> &selection =
                   std::vector<std::string>())
      : path(ut::tmpDir() + "/" + name) {
    ut::removeAll(path);
    REQUIRE(ut::makeDirs(path));
    REQUIRE(root.openRoot(path));
    extractor.reset(new unpack::Extractor(root, limits, selection));
  }

  std::string path;
  platform::Directory root;
  std::unique_ptr<unpack::Extractor> extractor;
};

unpack::Entry file(const std::string &path, uint64_t size = 0) {
  unpack::Entry entry;
  entry.path = path;
  entry.type = unpack::Entry::FILE;
  entry.size = size;
  return entry;
}

} // unnamed namespace

TEST("the extractor limits entries, depth and what it keeps") {
  std::string error;
  bool selected = false;
  unpack::Limits limits;
  limits.maxEntries = 100;
  limits.maxDepth = 5;
  limits.maxRetainedBytes = 2000;
  limits.maxLinkTarget = 10;
  Rig rig("limits", limits);
  unpack::Extractor &x = *rig.extractor;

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
  unpack::Entry link = file("l");
  link.type = unpack::Entry::SYMLINK;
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
  CHECK_CONTAINS(error, "too many names and link records");
}

TEST("the extractor limits the bytes and counts the copies") {
  std::string error;
  unpack::Limits limits;
  limits.maxBytes = 100;
  limits.maxBytesOption = "--max-size";
  Rig rig("limits-bytes", limits);
  unpack::Extractor &x = *rig.extractor;
  std::vector<uint8_t> data(60, 'x');
  REQUIRE(x.beginFile(file("a", 60), true, std::vector<unpack::Entry>(),
                      error));
  REQUIRE(x.write(data.data(), data.size(), error));
  REQUIRE(x.endFile(error));
  // 60 + 60 is more than 100.
  CHECK(!x.beginFile(file("b", 60), true, std::vector<unpack::Entry>(),
                     error));
  CHECK_CONTAINS(error, "100 bytes (--max-size)");
  // A size that overflows 64 bits when it is multiplied by the copies.
  std::vector<unpack::Entry> copies(3, file("c", 0));
  CHECK(!x.beginFile(file("c", UINT64_MAX / 2), true, copies, error));
  // Data beyond the declared size, and less of it.
  Rig more("limits-more", limits);
  REQUIRE(more.extractor->beginFile(file("a", 2), true,
                                    std::vector<unpack::Entry>(), error));
  CHECK(!more.extractor->write(data.data(), 3, error));
  CHECK_CONTAINS(error, "more data than its size");
  CHECK(!ut::pathExists(more.path + "/a"));
  Rig less("limits-less", limits);
  REQUIRE(less.extractor->beginFile(file("a", 5), true,
                                    std::vector<unpack::Entry>(), error));
  REQUIRE(less.extractor->write(data.data(), 3, error));
  CHECK(!less.extractor->endFile(error));
  CHECK_CONTAINS(error, "less data than its size");
  CHECK(!ut::pathExists(less.path + "/a"));
}

TEST("the extractor removes the file that it was writing") {
  std::string error;
  Rig rig("abandon", unpack::Limits());
  std::vector<uint8_t> data(10, 'x');

  {
    unpack::Extractor &x = *rig.extractor;
    REQUIRE(x.beginFile(file("done", 10), true,
                        std::vector<unpack::Entry>(), error));
    REQUIRE(x.write(data.data(), 10, error));
    REQUIRE(x.endFile(error));
    REQUIRE(x.beginFile(file("sub/partial", 10), true,
                        std::vector<unpack::Entry>(), error));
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
  REQUIRE(unpack::splitName("./a/b/", parts, error));
  CHECK_EQ(unpack::joinName(parts, parts.size()), "a/b");
  REQUIRE(unpack::splitName(".//a", parts, error));
  CHECK_EQ(unpack::joinName(parts, parts.size()), "a");
  REQUIRE(unpack::splitName(".", parts, error));
  CHECK(parts.empty());
  REQUIRE(unpack::splitName("./", parts, error));
  CHECK(parts.empty());
  CHECK(!unpack::splitName("/a", parts, error));
  CHECK(!unpack::splitName("a/../b", parts, error));
  CHECK(!unpack::splitName("a//b", parts, error));
  CHECK(!unpack::splitName("a//", parts, error));
  CHECK(!unpack::splitName(std::string("a\0b", 3), parts, error));
  CHECK(!unpack::splitName("..", parts, error));
  REQUIRE(unpack::splitName("a\\b:c", parts, error));
  CHECK_EQ(parts.size(), 1u);
  REQUIRE(unpack::splitName(std::string(255, 'x'), parts, error));
  CHECK(!unpack::splitName(std::string(256, 'x'), parts, error));
  CHECK(unpack::isSelectedBy("a", "a"));
  CHECK(unpack::isSelectedBy("a", "a/b"));
  CHECK(!unpack::isSelectedBy("a", "ab"));
  CHECK(!unpack::isSelectedBy("a/b", "a"));
  CHECK(unpack::isSelectedBy("", "anything"));
}


// Writing into a directory that exists.

namespace {

struct ArchiveItem {
  ArchiveItem(const std::string &name, unsigned mode,
              const std::string &data = std::string(), unsigned ino = 0)
      : name(name), mode(mode), data(data), ino(ino) {}

  std::string name;
  unsigned mode;
  std::string data;
  unsigned ino;
};

const unsigned FileMode = 0100644;
const unsigned DirMode = 040755;
const unsigned LinkMode = 0120777;

std::string hex8(unsigned value) {
  char text[16];
  snprintf(text, sizeof(text), "%08x", value);
  return text;
}

void pad4(std::string &text) {
  while (text.size() % 4 != 0)
    text += '\0';
}

// A cpio archive in the new format, written by hand.
std::string newcArchive(const std::vector<ArchiveItem> &items) {
  std::string out;
  unsigned ino = 1;

  for (const ArchiveItem &item : items) {
    const std::string name = item.name + std::string(1, '\0');
    out += "070701" + hex8(item.ino != 0 ? item.ino : ino++) +
           hex8(item.mode) + hex8(0) + hex8(0) + hex8(1) + hex8(1700000000) +
           hex8(static_cast<unsigned>(item.data.size())) + hex8(0) + hex8(0) +
           hex8(0) + hex8(0) + hex8(static_cast<unsigned>(name.size())) +
           hex8(0) + name;
    pad4(out);
    out += item.data;
    pad4(out);
  }

  const ArchiveItem trailer("TRAILER!!!", 0);
  const std::string name = trailer.name + std::string(1, '\0');
  out += "070701" + hex8(0) + hex8(0) + hex8(0) + hex8(0) + hex8(1) +
         hex8(0) + hex8(0) + hex8(0) + hex8(0) + hex8(0) + hex8(0) +
         hex8(static_cast<unsigned>(name.size())) + hex8(0) + name;
  pad4(out);
  return out;
}

// The content of a file, or what it is instead.
std::string slurp(const std::string &path) {
  struct stat st;

  if (lstat(path.c_str(), &st) != 0)
    return "<missing>";

  if (S_ISLNK(st.st_mode)) {
    std::string target;
    platform::readLink(path, target);
    return "<link to " + target + ">";
  }

  if (S_ISDIR(st.st_mode))
    return "<directory>";

  if (!S_ISREG(st.st_mode))
    return "<special>";

  std::string content;
  ut::readFile(path, content);
  return content;
}

unsigned long long inodeOf(const std::string &path) {
  struct stat st;
  return lstat(path.c_str(), &st) == 0
             ? static_cast<unsigned long long>(st.st_ino)
             : 0;
}

unsigned modeOf(const std::string &path) {
  struct stat st;
  return lstat(path.c_str(), &st) == 0 ? st.st_mode & 07777 : 0xffff;
}

// The names of temporary files that are left below 'dir'.
std::string leftovers(const std::string &dir) {
  std::string found;
  std::vector<platform::DirectoryEntry> entries;

  if (!platform::listDirectory(dir, entries))
    return found;

  for (const platform::DirectoryEntry &entry : entries) {
    if (entry.name.compare(0, 11, ".xc-unpack-") == 0)
      found += dir + "/" + entry.name + " ";

    if (entry.type == platform::FILE_DIRECTORY)
      found += leftovers(dir + "/" + entry.name);
  }

  return found;
}

// What is below 'dir', with the identity of every entry, to see that
// nothing changed.
std::string describe(const std::string &dir, const std::string &prefix = "") {
  std::string text;
  std::vector<platform::DirectoryEntry> entries;

  if (!platform::listDirectory(dir, entries))
    return "<cannot list " + dir + ">";

  for (const platform::DirectoryEntry &entry : entries) {
    const std::string path = dir + "/" + entry.name;
    struct stat st;
    lstat(path.c_str(), &st);
    text += prefix + entry.name + " " + std::to_string(st.st_ino) + " " +
            std::to_string(st.st_mode) + " " + std::to_string(st.st_size) +
            " " + std::to_string(st.st_mtime) + " " + slurp(path) + "\n";

    if (S_ISDIR(st.st_mode) && (st.st_mode & 0500) == 0500)
      text += describe(path, prefix + entry.name + "/");
  }

  return text;
}

bool isPreflighted(const std::string &name) {
  return name.compare(0, 6, "x-cpio") == 0 || name == "x-gzip-cpio" ||
         name == "x-xz-cpio" || name == "x-bzip2-cpio" || name == "x-xar";
}

// The archives that have d/, d/a.txt, d/lnk and big.bin of the model.
const char *const ModelFormats[] = {"x-cpio-newc", "x-cpio-odc", "x-cpio-crc",
                                    "x-gzip-cpio", "x-xz-cpio",  "x-bzip2-cpio",
                                    "x-aar",       "x-aea",      "x-xar"};

// Changes the current directory for the life of the object.
class WorkingDirectory {
public:
  explicit WorkingDirectory(const std::string &path) {
    char *old = getcwd(nullptr, 0);
    REQUIRE(old != nullptr);
    previous = old;
    free(old);
    REQUIRE(chdir(path.c_str()) == 0);
  }

  ~WorkingDirectory() {
    if (chdir(previous.c_str()) != 0)
      abort();
  }

private:
  std::string previous;
};

bool runsAsRoot() { return geteuid() == 0; }

// A failed check says which case it was.
void expectSame(const std::string &what, const std::string &got,
                const std::string &want) {
  CHECK_EQ(what + ": " + got, what + ": " + want);
}

void expectSame(const std::string &what, unsigned long long got,
                unsigned long long want) {
  CHECK_EQ(what + ": " + std::to_string(got),
           what + ": " + std::to_string(want));
}

} // unnamed namespace


TEST("x enters directories that exist and keeps what is in them") {
  for (const char *format : ModelFormats) {
    const std::string name = format;
    Sentinels s;
    s.make("exist-" + name);
    REQUIRE(ut::makeDirs(s.target + "/d"));
    REQUIRE(ut::writeFile(s.target + "/d/other", "other", 0644));
    REQUIRE(ut::writeFile(s.target + "/keep", "keep", 0644));
    REQUIRE(ut::makeDirs(s.target + "/e/deep"));
    REQUIRE(chmod((s.target + "/d").c_str(), 0700) == 0);
    REQUIRE(chmod(s.target.c_str(), 0711) == 0);
    const unsigned long long keepInode = inodeOf(s.target + "/keep");
    const unsigned long long otherInode = inodeOf(s.target + "/d/other");
    const Result fresh =
        runX(harness::dataFile(name + ".in"), s.work + "/fresh", {}, {});
    REQUIRE(fresh.status == 0);
    s.before = s.snapshot();
    const Result result =
        runX(harness::dataFile(name + ".in"), s.target, {}, {});
    expectSame(name + " status", result.status, 0);
    expectSame(name + " keep", slurp(s.target + "/keep"), "keep");
    expectSame(name + " keep inode", inodeOf(s.target + "/keep"), keepInode);
    expectSame(name + " other", slurp(s.target + "/d/other"), "other");
    expectSame(name + " other inode", inodeOf(s.target + "/d/other"),
               otherInode);
    // The modes of the archive are not applied to what existed.
    expectSame(name + " mode of d", modeOf(s.target + "/d"), 0700);
    expectSame(name + " mode of the root", modeOf(s.target), 0711);
    expectSame(name + " a.txt", slurp(s.target + "/d/a.txt"),
               slurp(s.work + "/fresh/d/a.txt"));
    expectSame(name + " big.bin", slurp(s.target + "/big.bin"),
               slurp(s.work + "/fresh/big.bin"));
    expectSame(name + " size", slurp(s.target + "/big.bin").size(), 70000);
    expectSame(name + " link", slurp(s.target + "/d/lnk"),
               "<link to a.txt>");
    expectSame(name + " outside", s.snapshot(), s.before);
    expectSame(name + " leftovers", leftovers(s.target), "");
  }
}

TEST("x without -f refuses an existing name, for cpio and XAR before the "
     "first write") {
  for (const char *format : ModelFormats) {
    const std::string name = format;
    Sentinels s;
    s.make("exists-" + name);
    // The last entry exists. The target has no d.
    REQUIRE(ut::writeFile(s.target + "/big.bin", "old", 0644));
    const Result result =
        runX(harness::dataFile(name + ".in"), s.target, {}, {});
    expectSame(name + " status", result.status, 1);
    CHECK_CONTAINS(result.err, "'big.bin' exists; use -f to replace it");
    expectSame(name + " old", slurp(s.target + "/big.bin"), "old");

    if (isPreflighted(name)) {
      expectSame(name + " d", slurp(s.target + "/d"), "<missing>");
      std::vector<platform::DirectoryEntry> entries;
      REQUIRE(platform::listDirectory(s.target, entries));
      expectSame(name + " entries", entries.size(), 1);
    }

    expectSame(name + " leftovers", leftovers(s.target), "");
    expectSame(name + " outside", s.snapshot(), s.before);
  }
}

TEST("x -f replaces files and links and keeps the data of other names") {
  for (const char *format : ModelFormats) {
    const std::string name = format;
    Sentinels s;
    s.make("replace-" + name);
    REQUIRE(ut::makeDirs(s.target + "/d"));
    // A file with another name, a link to a file outside, a file that
    // becomes a link, a file that is longer than the new one.
    REQUIRE(ut::writeFile(s.target + "/big.bin", "old data", 0600));
    REQUIRE(link((s.target + "/big.bin").c_str(),
                 (s.target + "/big.link").c_str()) == 0);
    REQUIRE(ut::makeSymlink("../outside/victim", s.target + "/d/a.txt"));
    REQUIRE(ut::writeFile(s.target + "/d/lnk", "was a file", 0644));
    REQUIRE(ut::writeFile(s.target + "/d/empty", std::string(5000, 'x'),
                          0644));
    s.before = s.snapshot();
    const Result result =
        runX(harness::dataFile(name + ".in"), s.target, {"-f"}, {});
    expectSame(name + " status " + result.err, result.status, 0);
    expectSame(name + " leftovers", leftovers(s.target), "");
    expectSame(name + " outside", s.snapshot(), s.before);
    expectSame(name + " other name", slurp(s.target + "/big.link"),
               "old data");
    CHECK(inodeOf(s.target + "/big.bin") != inodeOf(s.target + "/big.link"));
    expectSame(name + " link", slurp(s.target + "/d/lnk"),
               "<link to a.txt>");
    expectSame(name + " shorter", slurp(s.target + "/d/empty"), "");

    // What is there is what a new directory gets, apart from the extra name.
    const Result fresh =
        runX(harness::dataFile(name + ".in"), s.work + "/fresh", {}, {});
    REQUIRE(fresh.status == 0);
    Tree now, expected;
    std::string problems;
    readTree(s.target, "", now, problems);
    readTree(s.work + "/fresh", "", expected, problems);
    now.erase("big.link");
    expectSame(name + " names", static_cast<unsigned long long>(now.size()),
               expected.size());

    for (const std::pair<const std::string, Row> &item : expected) {
      const Tree::const_iterator it = now.find(item.first);
      REQUIRE(it != now.end());

      if (item.second.kind == "dir")
        continue;

      expectSame(item.first + " data", it->second.data, item.second.data);
      expectSame(item.first + " mode", it->second.permission,
                 item.second.permission);
      // An AEA archive has no times: the files get the time of the writing.
      if (name != "x-aea")
        expectSame(item.first + " time", it->second.mtime,
                   item.second.mtime);
    }

    expectSame(name + " problems", problems, "");
  }
}

TEST("x -f replaces files and links by hard links") {
  const char *const names[] = {"x-cpio-odc-links", "x-cpio-newc-links",
                               "x-xar-hardlinks"};

  for (const char *format : names) {
    const std::string name = format;
    Sentinels s;
    s.make("replace-links-" + name);
    REQUIRE(ut::makeDirs(s.target));
    REQUIRE(ut::writeFile(s.target + "/one", "old one", 0644));
    REQUIRE(ut::makeSymlink("../outside/victim", s.target + "/two"));
    s.before = s.snapshot();
    Result result = runX(harness::dataFile(name + ".in"), s.target, {}, {});
    expectSame(name + " without -f", result.status, 1);
    expectSame(name + " old one", slurp(s.target + "/one"), "old one");
    result = runX(harness::dataFile(name + ".in"), s.target, {"-f"}, {});
    expectSame(name + " status " + result.err, result.status, 0);
    const Expectation expectation = readExpectation(name);
    Tree tree;
    std::string problems;
    readTree(s.target, "", tree, problems);
    expectSame(name + " tree", problems + compareTree(tree,
                                                      expectation.rows) +
                                  compareLinks(tree, expectation), "");
    CHECK_EQ(inodeOf(s.target + "/one"), inodeOf(s.target + "/two"));
    expectSame(name + " outside", s.snapshot(), s.before);
    expectSame(name + " leftovers", leftovers(s.target), "");
  }
}

TEST("x refuses a directory against a file and the other way, also with -f") {
  for (const char *format : ModelFormats) {
    const std::string name = format;

    for (const bool force : {false, true}) {
      const std::string label =
          name + (force ? " with -f" : " without -f");
      const std::vector<std::string> options =
          force ? std::vector<std::string>({"-f"})
                : std::vector<std::string>();
      Sentinels s;
      // The archive writes big.bin (a file) after d (a directory).
      s.make("conflict-" + name + (force ? "-f" : ""));
      REQUIRE(ut::makeDirs(s.target + "/big.bin"));
      REQUIRE(ut::writeFile(s.target + "/big.bin/child", "child", 0644));
      std::string before = describe(s.target);
      Result result = runX(harness::dataFile(name + ".in"), s.target,
                           options, {});
      expectSame(label + " dir over file", result.status, 1);
      CHECK_CONTAINS(result.err, "'big.bin' is a directory in the target");

      if (isPreflighted(name))
        expectSame(label + " dir over file unchanged", describe(s.target),
                   before);

      expectSame(label + " child", slurp(s.target + "/big.bin/child"),
                 "child");

      // A file or a link where the archive has a directory.
      for (const bool symlink : {false, true}) {
        ut::removeAll(s.target);
        REQUIRE(ut::makeDirs(s.target));

        if (symlink)
          REQUIRE(ut::makeSymlink("../outside", s.target + "/d"));
        else
          REQUIRE(ut::writeFile(s.target + "/d", "a file", 0644));

        before = describe(s.target);
        result = runX(harness::dataFile(name + ".in"), s.target, options,
                      {});
        expectSame(label + " file over dir", result.status, 1);
        CHECK_CONTAINS(result.err, "'d' is ");
        CHECK_CONTAINS(result.err, "not a directory");
        expectSame(label + " file over dir unchanged", describe(s.target),
                   before);
        expectSame(label + " outside", s.snapshot(), s.before);
      }

      // A directory where the archive has a link.
      ut::removeAll(s.target);
      REQUIRE(ut::makeDirs(s.target + "/d/lnk"));
      before = describe(s.target);
      result = runX(harness::dataFile(name + ".in"), s.target, options, {});
      expectSame(label + " dir over link", result.status, 1);
      CHECK_CONTAINS(result.err, "'d/lnk' is a directory in the target");

      if (isPreflighted(name))
        expectSame(label + " dir over link unchanged", describe(s.target),
                   before);
      else
        CHECK(ut::pathExists(s.target + "/d/lnk"));
    }
  }
}

TEST("x never writes through a symbolic link that the target has") {
  const std::string archive =
      newcArchive({ArchiveItem("a/victim", FileMode, "overwritten"),
                   ArchiveItem("b", FileMode, "b")});
  const std::string path = ut::tmpDir() + "/through.cpio";
  REQUIRE(ut::writeFile(path, archive, 0644));

  for (const bool force : {false, true}) {
    for (const bool deep : {false, true}) {
      Sentinels s;
      s.make(std::string("through-") + (force ? "f" : "n") +
             (deep ? "-deep" : ""));
      REQUIRE(ut::makeDirs(s.target + "/sub"));
      const std::string where = deep ? "/sub/a" : "/a";
      REQUIRE(ut::makeSymlink(deep ? "../../outside" : "../outside",
                              s.target + where));
      std::string text = path;

      if (deep) {
        // The archive has the link in its path: sub/a/victim.
        text = ut::tmpDir() + "/through-deep.cpio";
        REQUIRE(ut::writeFile(
            text, newcArchive({ArchiveItem("sub/a/victim", FileMode, "x")}),
            0644));
      }

      const std::string before = describe(s.target);
      const Result result = runX(text, s.target,
                                 force ? std::vector<std::string>({"-f"})
                                       : std::vector<std::string>(),
                                 {});
      expectSame("through a link", result.status, 1);
      CHECK_CONTAINS(result.err, "is a symbolic link; it is not followed");
      expectSame("through a link: target", describe(s.target), before);
      expectSame("through a link: outside", s.snapshot(), s.before);
      expectSame("through a link: victim", slurp(s.work + "/outside/victim"),
                 "victim");
    }
  }

  // The same for a format that writes while it reads.
  Sentinels s;
  s.make("through-aar");
  REQUIRE(ut::makeSymlink("../outside", s.target + "/d"));
  const Result result =
      runX(harness::dataFile("x-aar.in"), s.target, {"-f"}, {});
  expectSame("through a link (Apple Archive)", result.status, 1);
  expectSame("through a link (Apple Archive): outside", s.snapshot(),
             s.before);
}

TEST("x does not enter a directory that it cannot open") {
  if (runsAsRoot())
    SKIP("root can open every directory");

  Sentinels s;
  s.make("closed");
  REQUIRE(ut::makeDirs(s.target + "/d"));
  REQUIRE(chmod((s.target + "/d").c_str(), 0000) == 0);

  for (const char *format : {"x-cpio-newc", "x-aar"}) {
    const Result result = runX(harness::dataFile(std::string(format) + ".in"),
                               s.target, {"-f"}, {});
    expectSame(std::string(format) + " status", result.status, 1);
    expectSame(std::string(format) + " mode", modeOf(s.target + "/d"), 0);
  }

  chmod((s.target + "/d").c_str(), 0700);
  CHECK(!ut::pathExists(s.target + "/big.bin"));
  CHECK_EQ(s.snapshot(), s.before);
}

TEST("x does not replace the input, also through another name") {
  const std::string work = ut::tmpDir() + "/input";
  ut::removeAll(work);
  REQUIRE(ut::makeDirs(work));
  const std::string input = work + "/input.cpio";
  const std::vector<ArchiveItem> items = {
      ArchiveItem("first", FileMode, "first"),
      ArchiveItem("input.cpio", FileMode, "overwritten"),
      ArchiveItem("copy.cpio", FileMode, "overwritten"),
      ArchiveItem("link.cpio", FileMode, "overwritten"),
      ArchiveItem("symlink.cpio", LinkMode, "elsewhere")};
  const std::string archive = newcArchive(items);
  REQUIRE(ut::writeFile(input, archive, 0644));
  REQUIRE(link(input.c_str(), (work + "/copy.cpio").c_str()) == 0);
  REQUIRE(ut::makeSymlink("input.cpio", work + "/link.cpio"));
  REQUIRE(ut::makeSymlink("input.cpio", work + "/symlink.cpio"));
  const std::string before = describe(work);

  // By the name of the input, a hard link to it, and a link that it was
  // named through; and a link that the archive has, over the input.
  const struct {
    const char *name;
    const char *via;
    const char *message;
  } cases[] = {{"by name", "input.cpio", "'input.cpio' is the input file"},
               {"by a hard link", "copy.cpio", "'input.cpio' is the input"},
               {"through a link", "link.cpio", "'link.cpio' is the input"},
               {"as a link", "symlink.cpio", "is the input file"}};

  for (const auto &item : cases) {
    for (const bool force : {false, true}) {
      WorkingDirectory here(work);
      std::vector<std::string> args = {"x", item.via};

      if (force)
        args.push_back("-f");

      const Result result = harness::runTool(args);
      const std::string label = std::string(item.name) +
                                (force ? " with -f" : " without -f");
      expectSame(label + " status", result.status, 1);
      CHECK_CONTAINS(result.err, "is the input file");
      expectSame(label + " tree", describe(work), before);
      std::string content;
      REQUIRE(ut::readFile(input, content));
      CHECK(content == archive);
    }
  }
}

TEST("x -v lists the entries as they are written, without a progress "
     "line") {
  const std::string archive = harness::dataFile("x-cpio-newc.in");
  const std::string work = ut::tmpDir() + "/verbose";
  ut::removeAll(work);
  REQUIRE(ut::makeDirs(work));
  Result result = harness::runTool({"x", archive, "-C", work + "/a", "-v"});
  expectSame("status", result.status, 0);
  CHECK(result.err.find('\r') == std::string::npos);
  CHECK(result.err.find('\x1b') == std::string::npos);
  const size_t dir = result.err.find("\n./d/\n");
  const size_t file = result.err.find("\n./d/a.txt\n");
  const size_t tab = result.err.find("\n./d/tab\\x09name\n");
  const size_t big = result.err.find("\n./big.bin\n");
  const size_t link = result.err.find("\n./d/lnk -> a.txt\n");
  const size_t summary = result.err.find("Extracted ");
  CHECK(result.err.compare(0, 5, "./d/\n") == 0);
  CHECK(file != std::string::npos && tab != std::string::npos);
  CHECK(big != std::string::npos && link != std::string::npos);
  CHECK(dir == std::string::npos || dir > 0);
  CHECK(file > 0 && file < big);
  // Symbolic links are made at the end.
  CHECK(big < link);
  CHECK(link < summary);
  CHECK(result.err.find("(replaced)") == std::string::npos);

  // Without -v there are no entry lines.
  result = harness::runTool({"x", archive, "-C", work + "/b"});
  CHECK(result.err.find("d/a.txt") == std::string::npos);

  // A replaced entry is marked.
  result = harness::runTool({"x", archive, "-C", work + "/a", "-v", "-f"});
  expectSame("status with -f", result.status, 0);
  CHECK_CONTAINS(result.err, "./d/a.txt (replaced)\n");
  CHECK_CONTAINS(result.err, "./d/lnk -> a.txt (replaced)\n");
  CHECK_CONTAINS(result.err, "./d/\n./d/a.txt (replaced)");

  // On a terminal -v has no progress line either.
  result = harness::runTool({"x", archive, "-C", work + "/c", "-v"}, true);
  expectSame("status on a terminal", result.status, 0);
  CHECK(result.err.find('\r') == std::string::npos);
  CHECK(result.err.find("Extracting: ") == std::string::npos);
  CHECK_CONTAINS(result.err, "\n./d/a.txt\n");
  CHECK_CONTAINS(result.err, "./d/lnk -> a.txt\n");
  result = harness::runTool({"x", archive, "-C", work + "/d"}, true);
  CHECK_CONTAINS(result.err, "\r\x1b[2KExtracting: ");
  CHECK(result.err.find("d/a.txt") == std::string::npos);
}

TEST("x of an Xcode .xip gives the tree with any number of threads") {
  for (const char *name :
       {"x-xip", "x-xip-links", "x-pbzx", "x-pbzx-odc-links"}) {
    const Expectation expectation = readExpectation(name);

    for (const char *jobs : {"1", "4"}) {
      Sentinels s;
      s.make(std::string("xip-") + name + jobs);
      const Result result = runX(harness::dataFile(std::string(name) + ".in"),
                                 s.target, {"-j", jobs}, {});
      expectSame(std::string(name) + " -j" + jobs + " status " + result.err,
                 result.status, 0);
      CHECK_CONTAINS(result.err, "Extracted ");
      Tree tree;
      std::string problems;
      readTree(s.target, "", tree, problems);
      expectSame(std::string(name) + " -j" + jobs + " tree",
                 problems + compareTree(tree, expectation.rows) +
                     compareLinks(tree, expectation),
                 "");
      expectSame("outside", s.snapshot(), s.before);
    }
  }

  // The same target again: the names exist, with -f they are replaced,
  // also the copies of hard links.
  Sentinels s;
  s.make("xip-again");
  const std::string archive = harness::dataFile("x-xip-links.in");
  Result result = runX(archive, s.target, {}, {});
  expectSame("first", result.status, 0);
  result = runX(archive, s.target, {}, {});
  expectSame("again", result.status, 1);
  CHECK_CONTAINS(result.err, "exists; use -f to replace it");
  result = runX(archive, s.target, {"-f", "-v"}, {});
  expectSame("replaced " + result.err, result.status, 0);
  CHECK_CONTAINS(result.err, "b (replaced)\n");
  expectSame("leftovers", leftovers(s.target), "");
}

TEST("x of an Xcode .xip stops at a damaged chunk and keeps what was written") {
  Sentinels s;
  s.make("xip-bad-chunk");
  const Result result =
      runX(harness::dataFile("xip-bad-chunk.in"), s.target, {}, {});
  expectSame("status", result.status, 1);
  CHECK_CONTAINS(result.err, "cannot extract");
  CHECK(ut::pathExists(s.target + "/d/a.txt"));
  CHECK(!ut::pathExists(s.target + "/big.bin"));
  expectSame("leftovers", leftovers(s.target), "");
  expectSame("outside", s.snapshot(), s.before);
}

TEST("--format xar reads an .xip as a XAR archive") {
  Result result = harness::runTool(
      {"--format", "xar", "ls", harness::dataFile("xip.in")});
  expectSame("ls", result.status, 0);
  CHECK_CONTAINS(result.out, "Content\tfile");
  CHECK_CONTAINS(result.out, "Metadata\tfile");
  // Metadata is compressed with bzip2, which x now reads in a XAR.
  const std::string target = ut::tmpDir() + "/xip-as-xar";
  result = harness::runTool({"--format", "xar", "x",
                             harness::dataFile("xip.in"), "-C", target});
  expectSame("x " + result.err, result.status, 0);
  CHECK(ut::pathExists(target + "/Content"));
  CHECK_EQ(slurp(target + "/Metadata").size(), 3000u);
}

namespace {

// What "x -v" with 'jobs' threads says and leaves in the target.
std::string outcome(const std::string &archive, const std::string &jobs,
                    const std::vector<std::string> &paths) {
  const std::string target = ut::tmpDir() + "/jobs/target";
  ut::removeAll(ut::tmpDir() + "/jobs");
  REQUIRE(ut::makeDirs(ut::tmpDir() + "/jobs"));
  const Result result = runX(archive, target, {"-v", "-j", jobs}, paths);
  std::string text = "status " + std::to_string(result.status) + "\n" +
                     result.out;
  // The summary has the time.
  std::string messages = result.err;
  const size_t at = messages.find(" in ", messages.find("Extracted "));

  if (at != std::string::npos)
    messages.erase(at, messages.find('\n', at) - at);

  text += messages;
  Tree tree;
  std::string problems;

  if (ut::pathExists(target))
    readTree(target, "", tree, problems);

  for (const Tree::value_type &item : tree) {
    const Row &row = item.second;
    text += item.first + " " + row.kind + " " +
            std::to_string(row.permission) + " " + std::to_string(row.size) +
            " " + (row.kind == "file" ? slurp(target + "/" + item.first)
                                      : row.data) +
            "\n";
  }

  return text + problems;
}

} // unnamed namespace

TEST("x of a disk image does the same with any number of threads") {
  struct Case {
    const char *name;
    const char *path;
  };

  const Case cases[] = {{"x-udif-big", ""},
                        {"x-udif-big", "big"},
                        {"x-udif", ""},
                        {"x-udif-dirlinks", ""},
                        {"x-udif-unreadable", "zip/type14"},
                        {"udif-full", ""},
                        {"udif-full", "zip/lzfse-attr"}};

  for (const Case &item : cases) {
    ut::Context context(std::string(item.name) + " " + item.path);
    const std::string archive =
        harness::dataFile(std::string(item.name) + ".in");
    const std::vector<std::string> paths =
        *item.path ? std::vector<std::string>(1, item.path)
                   : std::vector<std::string>();
    const std::string expected = outcome(archive, "1", paths);

    for (const char *jobs : {"2", "3", "8"})
      CHECK(outcome(archive, jobs, paths) == expected);
  }
}

// A block that cannot be decoded stops at the same entry, with the same
// message, and what came before it is there.
TEST("x of a damaged disk image fails the same with any number of threads") {
  const std::string image = slurp(harness::dataFile("x-udif-big.in"));
  const std::string archive = ut::tmpDir() + "/damaged.dmg";
  int failures = 0;

  for (size_t i = 1; i < 16; i++) {
    std::string damaged = image;

    for (size_t k = 0; k < 8; k++)
      damaged[image.size() / 20 * i + k] ^= 0x55;

    REQUIRE(ut::writeFile(archive, damaged, 0644));
    ut::Context context("damage " + std::to_string(i));
    const std::string expected = outcome(archive, "1", {});
    failures += expected.compare(0, 9, "status 0\n") != 0;

    for (const char *jobs : {"2", "8"})
      CHECK(outcome(archive, jobs, {}) == expected);
  }

  CHECK(failures > 3);
}

TEST("x makes the hard links of a disk image") {
  const std::string work = ut::tmpDir() + "/hardlinks";
  ut::removeAll(work);
  REQUIRE(ut::makeDirs(work));
  const std::string archive = harness::dataFile("x-udif-big.in");
  const std::string target = work + "/target";
  Result result = runX(archive, target, {"-v"}, {});
  expectSame("status " + result.err, result.status, 0);
  CHECK_CONTAINS(result.err, ", 2 hard links");

  for (int pass = 0; pass < 2; pass++) {
    struct stat first, info;
    REQUIRE(lstat((target + "/big/shared").c_str(), &first) == 0);
    CHECK_EQ(first.st_nlink, 3u);

    for (const char *link : {"/small/linked-1", "/small/linked-2"}) {
      REQUIRE(lstat((target + link).c_str(), &info) == 0);
      CHECK_EQ(info.st_ino, first.st_ino);
    }

    expectSame("leftovers", leftovers(target), "");
    result = runX(archive, target, {"-f", "-j", pass ? "1" : "4"}, {});
    expectSame("again " + result.err, result.status, 0);
  }

  // The later paths are enough to get a file each; the first one that is
  // selected is written.
  result = runX(archive, work + "/part", {}, {"small"});
  expectSame("part " + result.err, result.status, 0);
  struct stat one, two;
  REQUIRE(lstat((work + "/part/small/linked-1").c_str(), &one) == 0);
  REQUIRE(lstat((work + "/part/small/linked-2").c_str(), &two) == 0);
  CHECK_EQ(one.st_ino, two.st_ino);
  CHECK_EQ(one.st_nlink, 2u);
}

TEST("x enters a target that has content for disk images, and -f again") {
  for (const char *format : {"x-udif", "x-macbinary"}) {
    const std::string name = format;
    const Expectation expectation = readExpectation(name);
    Sentinels s;
    s.make("image-" + name);
    REQUIRE(ut::writeFile(s.target + "/keep", "keep", 0644));
    const std::string archive = harness::dataFile(name + ".in");
    Result result = runX(archive, s.target, {}, expectation.args);
    expectSame(name + " status " + result.err, result.status, 0);
    Tree tree;
    std::string problems;
    readTree(s.target, "", tree, problems);
    expectSame(name + " keep", slurp(s.target + "/keep"), "keep");
    tree.erase("keep");
    expectSame(name + " tree", problems + compareTree(tree,
                                                      expectation.rows), "");
    // The names exist now.
    result = runX(archive, s.target, {}, expectation.args);
    expectSame(name + " again", result.status, 1);
    CHECK_CONTAINS(result.err, "exists; use -f to replace it");
    result = runX(archive, s.target, {"-f"}, expectation.args);
    expectSame(name + " with -f " + result.err, result.status, 0);
    // The directories existed: they have the times of the writing in them.
    tree.clear();
    readTree(s.target, "", tree, problems);
    tree.erase("keep");
    std::vector<std::vector<std::string> > rows;

    for (const std::vector<std::string> &row : expectation.rows) {
      if (row[2] != "dir")
        rows.push_back(row);
    }

    for (Tree::iterator it = tree.begin(); it != tree.end();) {
      if (it->second.kind == "dir")
        tree.erase(it++);
      else
        ++it;
    }

    expectSame(name + " tree again", problems + compareTree(tree, rows), "");
    expectSame(name + " leftovers", leftovers(s.target), "");
    expectSame(name + " outside", s.snapshot(), s.before);
  }
}

TEST("x does not replace a name that the archive has twice or in two kinds") {
  struct Case {
    const char *name;
    std::vector<ArchiveItem> items;
    const char *error;
    const char *kept; // the content of foo afterwards
  };

  const Case cases[] = {
      {"two files",
       {ArchiveItem("foo", FileMode, "one"), ArchiveItem("foo", FileMode,
                                                         "two")},
       "collides", "one"},
      {"a file and a link",
       {ArchiveItem("foo", FileMode, "one"), ArchiveItem("foo", LinkMode,
                                                         "x")},
       "collides", "one"},
      // The link is made at the end, which is not reached.
      {"a link and a file",
       {ArchiveItem("foo", LinkMode, "x"), ArchiveItem("foo", FileMode,
                                                       "one")},
       "collides", "old"},
      // The first pass sees that foo is not a directory.
      {"a file and a directory below it",
       {ArchiveItem("foo", FileMode, "one"),
        ArchiveItem("foo/bar", FileMode, "two")},
       "'foo' is not a directory", "old"}};

  for (const Case &item : cases) {
    Sentinels s;
    s.make(std::string("twice-") + item.name);
    REQUIRE(ut::makeDirs(s.target));
    REQUIRE(ut::writeFile(s.target + "/foo", "old", 0644));
    const std::string path = ut::tmpDir() + "/twice.cpio";
    REQUIRE(ut::writeFile(path, newcArchive(item.items), 0644));
    const Result result = runX(path, s.target, {"-f"}, {});
    expectSame(std::string(item.name) + " status", result.status, 1);
    CHECK_CONTAINS(result.err, item.error);
    expectSame(std::string(item.name) + " old entry",
               slurp(s.target + "/foo"), item.kept);
    expectSame(std::string(item.name) + " leftovers", leftovers(s.target),
               "");
    expectSame(std::string(item.name) + " outside", s.snapshot(), s.before);
  }

  // A directory that exists: one entry for it is fine, a second is not, and
  // a file that comes after it with its name is refused.
  Sentinels s;
  s.make("twice-dir");
  REQUIRE(ut::makeDirs(s.target + "/d"));
  REQUIRE(chmod((s.target + "/d").c_str(), 0700) == 0);
  const std::string path = ut::tmpDir() + "/twice-dir.cpio";
  REQUIRE(ut::writeFile(path, newcArchive({ArchiveItem("d/f", FileMode, "f"),
                                           ArchiveItem("d", DirMode)}),
                        0644));
  Result result = runX(path, s.target, {}, {});
  expectSame("directory entry after its content", result.status, 0);
  expectSame("directory mode", modeOf(s.target + "/d"), 0700);
  REQUIRE(ut::writeFile(path, newcArchive({ArchiveItem("d", DirMode),
                                           ArchiveItem("d", DirMode)}),
                        0644));
  result = runX(path, s.target, {}, {});
  expectSame("directory twice", result.status, 1);
  CHECK_CONTAINS(result.err, "in the archive twice");
}

TEST("x does not replace a FIFO") {
  Sentinels s;
  s.make("fifo");
  REQUIRE(ut::makeDirs(s.target));
  REQUIRE(mkfifo((s.target + "/big.bin").c_str(), 0600) == 0);

  for (const bool force : {false, true}) {
    const Result result =
        runX(harness::dataFile("x-cpio-newc.in"), s.target,
             force ? std::vector<std::string>({"-f"})
                   : std::vector<std::string>(),
             {});
    expectSame("fifo status", result.status, 1);
    struct stat st;
    REQUIRE(lstat((s.target + "/big.bin").c_str(), &st) == 0);
    CHECK(S_ISFIFO(st.st_mode));
  }

  CHECK(!ut::pathExists(s.target + "/d"));
}

TEST("x -f after a failure keeps what was replaced and what was not reached") {
  Sentinels s;
  s.make("failure");
  REQUIRE(ut::makeDirs(s.target + "/d"));
  REQUIRE(ut::writeFile(s.target + "/d/a.txt", "old a", 0644));
  // The segment that holds the end of big.bin is bad (h-aea-bad-segment).
  REQUIRE(ut::writeFile(s.target + "/big.bin", "old big", 0644));
  const Result result =
      runX(harness::dataFile("h-aea-bad-segment.in"), s.target, {"-f"}, {});
  expectSame("status", result.status, 1);
  expectSame("replaced before", slurp(s.target + "/d/a.txt").size(), 3000);
  expectSame("kept", slurp(s.target + "/big.bin"), "old big");
  expectSame("leftovers", leftovers(s.target), "");
  expectSame("outside", s.snapshot(), s.before);
}

TEST("x takes the current directory without -C, and -C with links") {
  const std::string archive = harness::dataFile("x-cpio-newc.in");
  const std::string work = ut::tmpDir() + "/cwd";
  ut::removeAll(work);
  REQUIRE(ut::makeDirs(work + "/here"));
  REQUIRE(ut::makeDirs(work + "/real/sub"));
  REQUIRE(ut::makeSymlink("real", work + "/link"));

  {
    WorkingDirectory here(work + "/here");
    Result result = harness::runTool({"x", archive});
    expectSame("no -C status", result.status, 0);
    CHECK(ut::pathExists(work + "/here/d/a.txt"));
    result = harness::runTool({"x", archive});
    expectSame("no -C twice", result.status, 1);
    CHECK_CONTAINS(result.err, "exists; use -f to replace it");
    result = harness::runTool({"x", archive, "-f", "-C", "."});
    expectSame("-C . with -f", result.status, 0);
    result = harness::runTool({"x", archive, "-C", ""});
    expectSame("-C empty", result.status, 1);
    // The input is in the current directory and the archive names it.
    REQUIRE(ut::writeFile(work + "/here/in.cpio",
                          newcArchive({ArchiveItem("in.cpio", FileMode,
                                                   "x")}),
                          0644));
    result = harness::runTool({"x", "in.cpio", "-f"});
    expectSame("input in the current directory", result.status, 1);
    CHECK_CONTAINS(result.err, "is the input file");
  }

  // A link is followed in the path of -C, but not as the target itself.
  Result result = runX(archive, work + "/link/", {}, {});
  expectSame("-C link/", result.status, 0);
  CHECK(ut::pathExists(work + "/real/d/a.txt"));
  result = runX(archive, work + "/link/./sub", {}, {});
  expectSame("-C link/./sub", result.status, 0);
  CHECK(ut::pathExists(work + "/real/sub/d/a.txt"));
  result = runX(archive, work + "/link/.", {"-f"}, {});
  expectSame("-C link/.", result.status, 0);
  result = runX(archive, work + "/link", {"-f"}, {});
  expectSame("-C link", result.status, 1);
  CHECK_CONTAINS(result.err, "is a symbolic link");
}

TEST("x finds a name that the file system takes for another one") {
  Sentinels s;
  s.make("alias");
  REQUIRE(ut::makeDirs(s.target));
  REQUIRE(ut::writeFile(s.target + "/Foo", "old", 0644));
  REQUIRE(ut::makeDirs(s.target + "/Dir"));
  REQUIRE(ut::writeFile(s.target + "/Dir/keep", "keep", 0644));

  if (ut::pathExists(s.target + "/foo"))
    ; // Case-insensitive: the cases below.
  else
    SKIP("the file system distinguishes case");

  const std::string path = ut::tmpDir() + "/alias.cpio";
  const std::vector<std::vector<ArchiveItem> > archives = {
      {ArchiveItem("foo", FileMode, "new")},
      {ArchiveItem("foo", LinkMode, "x")},
      {ArchiveItem("dir/x", FileMode, "x")}};

  for (const std::vector<ArchiveItem> &items : archives) {
    for (const bool force : {false, true}) {
      REQUIRE(ut::writeFile(path, newcArchive(items), 0644));
      const std::string before = describe(s.target);
      const Result result = runX(path, s.target,
                                 force ? std::vector<std::string>({"-f"})
                                       : std::vector<std::string>(),
                                 {});
      expectSame(items[0].name + " status", result.status, 1);
      CHECK_CONTAINS(result.err, "collides");
      expectSame(items[0].name + " unchanged", describe(s.target), before);
      expectSame(items[0].name + " leftovers", leftovers(s.target), "");
    }
  }
}

namespace {

// An extractor on a directory that exists and has content.
struct ExistingRig {
  ExistingRig(const std::string &name, const unpack::Limits &limits,
              bool replace)
      : path(ut::tmpDir() + "/" + name) {
    ut::removeAll(path);
    REQUIRE(ut::makeDirs(path));
    this->limits = limits;
    this->replace = replace;
  }

  // Call after the directory has its content.
  void open(const std::vector<unpack::FileKey> &input =
                std::vector<unpack::FileKey>()) {
    REQUIRE(root.openRoot(path));
    extractor.reset(new unpack::Extractor(root, limits,
                                           std::vector<std::string>()));
    extractor->setReplace(replace);
    extractor->setInput(input);
    std::string error;
    REQUIRE(extractor->rootReady(error));
  }

  std::string path;
  unpack::Limits limits;
  bool replace;
  platform::Directory root;
  std::unique_ptr<unpack::Extractor> extractor;
};

// Writes a file of 'size' bytes of 'fill'.
bool writeEntry(unpack::Extractor &x, const std::string &path, size_t size,
                char fill, std::string &error) {
  const std::vector<uint8_t> data(size, static_cast<uint8_t>(fill));

  return x.beginFile(file(path, size), true, std::vector<unpack::Entry>(),
                     error) &&
         x.write(data.data(), data.size(), error) && x.endFile(error);
}

// Replaces the name of the file that is being written by a directory once
// the data is written, so that the rename fails.
class Saboteur : public unpack::Progress {
public:
  Saboteur(const std::string &path, uint64_t trigger)
      : path(path), trigger(trigger), done(false) {}

  void update(uint64_t, uint64_t bytes) override {
    if (done || bytes < trigger)
      return;

    done = true;
    REQUIRE(unlink(path.c_str()) == 0);
    REQUIRE(mkdir(path.c_str(), 0755) == 0);
  }

private:
  std::string path;
  uint64_t trigger;
  bool done;
};

} // unnamed namespace

TEST("the extractor keeps the old entry and removes its temporary file when "
     "the rename fails") {
  std::string error;
  ExistingRig rig("rename-fails", unpack::Limits(), true);
  REQUIRE(ut::writeFile(rig.path + "/f", "old"));
  rig.open();
  Saboteur saboteur(rig.path + "/f", 10);
  rig.extractor->setProgress(&saboteur);
  CHECK(!writeEntry(*rig.extractor, "f", 10, 'n', error));
  CHECK_CONTAINS(error, "cannot replace 'f'");
  // The directory that took the name stays, the temporary file is gone.
  expectSame("f", slurp(rig.path + "/f"), "<directory>");
  expectSame("leftovers", leftovers(rig.path), "");
}

TEST("the extractor keeps the old file when writing fails") {
  std::string error;
  ExistingRig rig("write-fails", unpack::Limits(), true);
  REQUIRE(ut::writeFile(rig.path + "/f", "old"));
  rig.open();
  struct rlimit old;
  REQUIRE(getrlimit(RLIMIT_FSIZE, &old) == 0);
  void (*const previous)(int) = signal(SIGXFSZ, SIG_IGN);
  struct rlimit small = old;
  small.rlim_cur = 100;
  REQUIRE(setrlimit(RLIMIT_FSIZE, &small) == 0);
  const bool written = writeEntry(*rig.extractor, "f", 5000, 'n', error);
  REQUIRE(setrlimit(RLIMIT_FSIZE, &old) == 0);
  signal(SIGXFSZ, previous);
  CHECK(!written);
  CHECK_CONTAINS(error, "cannot write 'f'");
  expectSame("old", slurp(rig.path + "/f"), "old");
  expectSame("leftovers", leftovers(rig.path), "");
}

TEST("the extractor replaces a file once and counts what the target has") {
  std::string error;
  unpack::Limits limits;
  ExistingRig rig("replace-once", limits, true);
  REQUIRE(ut::writeFile(rig.path + "/f", "old"));
  REQUIRE(ut::writeFile(rig.path + "/g", "old"));
  rig.open();
  unpack::Extractor &x = *rig.extractor;
  REQUIRE(writeEntry(x, "f", 4, 'a', error));
  expectSame("f", slurp(rig.path + "/f"), "aaaa");
  CHECK(!writeEntry(x, "f", 4, 'b', error));
  CHECK_CONTAINS(error, "collides");
  expectSame("f again", slurp(rig.path + "/f"), "aaaa");
  // A name that is new is created exclusively, a second time it collides.
  REQUIRE(writeEntry(x, "h", 1, 'c', error));
  CHECK(!writeEntry(x, "h", 1, 'd', error));
  CHECK_CONTAINS(error, "collides");
  expectSame("g untouched", slurp(rig.path + "/g"), "old");
  expectSame("leftovers", leftovers(rig.path), "");
}

TEST("the extractor counts the names of the target against the memory limit") {
  std::string error;
  unpack::Limits limits;
  limits.maxRetainedBytes = 64 * 20;
  ExistingRig rig("names-limit", limits, true);

  for (int i = 0; i < 40; i++)
    REQUIRE(ut::writeFile(rig.path + "/file-" + std::to_string(i), "x"));

  REQUIRE(rig.root.openRoot(rig.path));
  unpack::Extractor x(rig.root, limits, std::vector<std::string>());
  CHECK(!x.rootReady(error));
  CHECK_CONTAINS(error, "too many entries");

  // Below the limit it works, and the names count with the directories.
  ExistingRig small("names-limit-ok", limits, true);

  for (int i = 0; i < 5; i++)
    REQUIRE(ut::writeFile(small.path + "/f" + std::to_string(i), "x"));

  small.open();
  REQUIRE(writeEntry(*small.extractor, "f1", 3, 'z', error));
  CHECK(!writeEntry(*small.extractor, "f1", 3, 'y', error));
}

TEST("the extractor does not replace the input, a link to it or a copy") {
  std::string error;
  ExistingRig rig("input-identity", unpack::Limits(), true);
  REQUIRE(ut::writeFile(rig.path + "/in", "input"));
  REQUIRE(link((rig.path + "/in").c_str(), (rig.path + "/hard").c_str()) ==
          0);
  REQUIRE(ut::makeSymlink("in", rig.path + "/soft"));
  REQUIRE(ut::writeFile(rig.path + "/other", "other"));
  platform::FileInfo info, linkInfo;
  REQUIRE(platform::getFileInfo(rig.path + "/in", false, info));
  REQUIRE(platform::getFileInfo(rig.path + "/soft", false, linkInfo));
  std::vector<unpack::FileKey> input;
  input.push_back(unpack::FileKey(info.device, info.file));
  input.push_back(unpack::FileKey(linkInfo.device, linkInfo.file));
  rig.open(input);
  unpack::Extractor &x = *rig.extractor;

  for (const char *name : {"in", "hard", "soft"}) {
    CHECK(!writeEntry(x, name, 3, 'n', error));
    CHECK_CONTAINS(error, "is the input file");
    unpack::Entry entry = file(name);
    entry.type = unpack::Entry::SYMLINK;
    entry.link = "elsewhere";
    CHECK(!x.makeSymlink(entry, error));
    CHECK_CONTAINS(error, "is the input file");
    CHECK(!x.checkDestination(entry, error));
  }

  expectSame("input", slurp(rig.path + "/in"), "input");
  expectSame("hard link", slurp(rig.path + "/hard"), "input");
  expectSame("link", slurp(rig.path + "/soft"), "<link to in>");
  REQUIRE(writeEntry(x, "other", 3, 'n', error));
  expectSame("other", slurp(rig.path + "/other"), "nnn");
}

TEST("x works with few descriptors and leaves none open") {
  const std::string work = ut::tmpDir() + "/descriptors";
  ut::removeAll(work);
  // A tree of directories that exist, 40 levels deep.
  std::string deep = "d0";

  for (int i = 1; i < 40; i++)
    deep += "/d" + std::to_string(i);

  REQUIRE(ut::makeDirs(work + "/" + deep));
  std::vector<ArchiveItem> items;
  std::string path;

  for (int i = 0; i < 40; i++) {
    path += (i == 0 ? "" : "/") + std::string("d") + std::to_string(i);
    items.push_back(ArchiveItem(path + "/f", FileMode, "x"));
  }

  const std::string archive = ut::tmpDir() + "/descriptors.cpio";
  REQUIRE(ut::writeFile(archive, newcArchive(items), 0644));
  int before = 0;

  for (int i = 0; i < 256; i++)
    before += fcntl(i, F_GETFD) != -1;

  struct rlimit old;
  REQUIRE(getrlimit(RLIMIT_NOFILE, &old) == 0);
  struct rlimit low = old;
  low.rlim_cur = static_cast<rlim_t>(before + 12);
  REQUIRE(setrlimit(RLIMIT_NOFILE, &low) == 0);
  const Result result = runX(archive, work, {"-f"}, {});
  REQUIRE(setrlimit(RLIMIT_NOFILE, &old) == 0);
  expectSame("status " + result.err, result.status, 0);
  CHECK(ut::pathExists(work + "/" + deep + "/f"));
  int after = 0;

  for (int i = 0; i < 256; i++)
    after += fcntl(i, F_GETFD) != -1;

  expectSame("descriptors", after, before);
}

TEST("package components share the hard link budget") {
  std::string data = newcArchive({ArchiveItem("a", FileMode, "", 42),
                                  ArchiveItem("b", FileMode, "x", 42)});
  // Both headers have a link count of two.
  data.replace(38, 8, hex8(2));
  data.replace(112 + 38, 8, hex8(2));
  archive::MemorySource source(
      reinterpret_cast<const uint8_t *>(data.data()), data.size());
  io::StdioSink sink(stderr);
  io::Output output(sink, sink);
  handler::Request request;
  handler::Context context(source, request, output);
  unpack::Limits limits;
  limits.maxRetainedBytes = 2000;
  Rig rig("package-budget", limits);
  handler::CpioPart part;
  std::string error;
  part.prefix = "A.pkg/Payload";
  handler::CpioExtraction a(context, source, part, *rig.extractor);
  REQUIRE(a.scan(error));
  part.prefix = "B.pkg/Payload";
  handler::CpioExtraction b(context, source, part, *rig.extractor);
  CHECK(!b.scan(error));
  CHECK_CONTAINS(error, "2000");
}

TEST("the hard links of a cpio archive count against the memory limit") {
  std::vector<ArchiveItem> items;

  for (int i = 0; i < 4; i++)
    items.push_back(ArchiveItem("f" + std::to_string(i), FileMode, "x",
                                static_cast<unsigned>(40 + i)));

  std::string data = newcArchive(items);
  unpack::Limits limits;
  limits.maxRetainedBytes = 2000;
  io::StdioSink sink(stderr);
  io::Output output(sink, sink);
  handler::Request request;
  std::string error;

  // Files with one link are not kept.
  {
    archive::MemorySource source(
        reinterpret_cast<const uint8_t *>(data.data()), data.size());
    handler::Context context(source, request, output);
    Rig rig("cpio-budget-files", limits);
    handler::CpioExtraction extraction(context, source, handler::CpioPart(),
                                       *rig.extractor);
    CHECK(extraction.scan(error));
  }

  // Now with two links each. An entry takes 120 bytes: the header, the name and
  // the data, padded.
  for (size_t i = 0; i < items.size(); i++)
    data.replace(i * 120 + 38, 8, hex8(2));

  archive::MemorySource source(
      reinterpret_cast<const uint8_t *>(data.data()), data.size());
  handler::Context context(source, request, output);
  Rig rig("cpio-budget-links", limits);
  handler::CpioExtraction extraction(context, source, handler::CpioPart(),
                                     *rig.extractor);
  CHECK(!extraction.scan(error));
  CHECK_CONTAINS(error, "too many names and link records");
}

TEST("package preflight charges the memory for symbolic link targets") {
  const std::string data = newcArchive({
      ArchiveItem("first", FileMode, "data"),
      ArchiveItem("later", 0120777, std::string(4096, 'a'))});
  archive::MemorySource source(
      reinterpret_cast<const uint8_t *>(data.data()), data.size());
  io::StdioSink sink(stderr);
  io::Output output(sink, sink);
  handler::Request request;
  handler::Context context(source, request, output);
  unpack::Limits limits;
  limits.maxRetainedBytes = 2000;
  Rig rig("package-link-target-budget", limits);
  handler::CpioPart part;
  part.prefix = "Payload";
  std::string error;
  handler::CpioExtraction extraction(context, source, part, *rig.extractor);

  CHECK(!extraction.scan(error));
  CHECK_CONTAINS(error, "2000");
  CHECK(!ut::pathExists(rig.path + "/Payload"));
}

TEST("cat checks the XAR data of expanded members") {
  for (const std::string part : {"Payload", "Scripts"}) {
    for (const std::string field : {"bad_archived", "bad_checksum",
                                    "size_lie"}) {
      const std::string path =
          harness::dataFile("h-pkg-" + part + "-" + field + ".in");
      Result result = harness::runTool({"cat", path, part + "/d/a.txt"});
      CHECK_EQ(result.status, 1);
      CHECK(result.out.empty());
      result = harness::runTool(
          {"cat", "--no-verify", path, part + "/d/a.txt"});
      CHECK_EQ(result.status, field == "size_lie" ? 1 : 0);
    }
  }
}

#endif

TEST("x counts the whole package against --max-size") {
  // Payload has 73030 bytes of files, Bom and PackageInfo 330 more, Scripts
  // 37.
  const std::string archive = harness::dataFile("x-pkg-flat.in");
  const std::string work = ut::tmpDir() + "/pkg-limit";
  Result result = runX(archive, work + "1", {"--max-size", "73396"}, {});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "--max-size");
  CHECK(!ut::pathExists(work + "1"));
  REQUIRE(ut::makeDirs(work + "1"));
  REQUIRE(ut::writeFile(work + "1/Bom", "old", 0644));
  result = runX(archive, work + "1", {"-f", "--max-size", "73396"}, {});
  CHECK_EQ(result.status, 1);
  expectSame("original", slurp(work + "1/Bom"), "old");
  CHECK(!ut::pathExists(work + "1/Payload"));
  result = runX(archive, work + "2", {"--max-size", "73397"}, {});
  CHECK_EQ(result.status, 0);
}

TEST("x of a package checks the tree of Payload against the target before it "
     "writes anything") {
  Sentinels s;
  s.make("pkg-existing");
  const std::string archive = harness::dataFile("x-pkg-flat.in");
  REQUIRE(ut::makeDirs(s.target + "/Payload/d"));
  REQUIRE(ut::writeFile(s.target + "/Payload/d/a.txt", "old", 0644));
  REQUIRE(ut::writeFile(s.target + "/keep", "keep", 0644));
  Result result = runX(archive, s.target, {}, {});
  expectSame("status", result.status, 1);
  CHECK_CONTAINS(result.err, "exists; use -f to replace it");
  // Nothing was written: not even the members that come before Payload.
  CHECK(!ut::pathExists(s.target + "/Bom"));
  CHECK(!ut::pathExists(s.target + "/Payload/big.bin"));
  expectSame("old", slurp(s.target + "/Payload/d/a.txt"), "old");
  result = runX(archive, s.target, {"-f"}, {});
  expectSame("with -f " + result.err, result.status, 0);
  expectSame("new", slurp(s.target + "/Payload/d/a.txt").size(), 3000u);
  expectSame("keep", slurp(s.target + "/keep"), "keep");
  expectSame("leftovers", leftovers(s.target), "");
  expectSame("outside", s.snapshot(), s.before);
}
