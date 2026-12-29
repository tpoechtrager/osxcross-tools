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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/formats/extract/extractor.h"
#include "common/formats/extract/cpio-extraction.h"

#include <sys/stat.h>
#include <unistd.h>

#include "common/formats/archive/cpio-writer.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

#ifndef _WIN32

namespace {

unpack::Entry makeEntry(const std::string &path, unpack::Entry::Type type,
                        uint32_t mode, uint64_t size = 0) {
  unpack::Entry entry;
  entry.path = path;
  entry.type = type;
  entry.hasMode = true;
  entry.mode = mode;
  entry.size = size;
  return entry;
}

// Writes one entry as a format would: scan, then create it.
bool put(unpack::Extractor &extractor, const unpack::Entry &entry,
         const std::string &data, std::string &error) {
  bool selected = false;

  if (!extractor.scan(entry, selected, error))
    return false;

  if (!selected)
    return true;

  switch (entry.type) {
  case unpack::Entry::DIRECTORY:
    return extractor.makeDirectory(entry, error);
  case unpack::Entry::SYMLINK:
    return extractor.makeSymlink(entry, error);
  case unpack::Entry::FILE:
    return extractor.beginFile(entry, true, std::vector<unpack::Entry>(),
                               error) &&
           extractor.write(reinterpret_cast<const uint8_t *>(data.data()),
                           data.size(), error) &&
           extractor.endFile(error);
  default:
    return false;
  }
}

std::string contentOf(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

unsigned modeOf(const std::string &path) {
  struct stat info;
  REQUIRE(lstat(path.c_str(), &info) == 0);
  return info.st_mode & 07777;
}

// A fresh directory with an open root.
struct Target {
  explicit Target(const std::string &name)
      : path(ut::tmpDir() + "/" + name) {
    ut::removeAll(path);
    REQUIRE(ut::makeDirs(path));
    REQUIRE(root.openRoot(path));
  }

  std::string path;
  platform::Directory root;
};

} // unnamed namespace

// With setPreflight() a conflict in a whole tree stops scan(), before
// anything is written.
TEST("a cpio tree with a conflict is refused before writing") {
  for (const bool link : {false, true}) {
    ut::Context context(link ? "below a link" : "below a file");
    compress::MemorySink sink;
    archive::CpioWriter writer(sink);
    std::string error;
    const auto add = [&](const std::string &name, uint32_t mode, uint64_t ino,
                         const std::string &data) {
      archive::CpioEntry entry;
      entry.name = name;
      entry.mode = mode;
      entry.ino = ino;
      entry.nlink = 1;
      entry.size = data.size();
      REQUIRE(writer.addEntry(entry, error));
      REQUIRE(writer.writeData(
          reinterpret_cast<const uint8_t *>(data.data()), data.size(), error));
    };
    add(".", 040755, 0, "");
    add("./first", 0100644, 1, "1");
    add("./a", link ? 0120755 : 0100644, 2, "first");
    add("./a/x", 0100644, 3, "x");
    REQUIRE(writer.finish(error));

    Target target("cpio-preflight");
    unpack::Extractor extractor(target.root, unpack::Limits(),
                                std::vector<std::string>());
    REQUIRE(extractor.rootReady(error));
    unpack::CpioExtraction extraction(
        extractor,
        [&sink](archive::CpioHandler &handler, std::string &reason) {
          archive::CpioReader reader(handler);
          return reader.feed(sink.bytes.data(), sink.bytes.size(), reason);
        },
        "", 0);
    extraction.setPreflight();
    CHECK(!extraction.scan(error));
    CHECK(!ut::pathExists(target.path + "/first"));
  }
}

TEST("a tree is written with its modes and links") {
  Target target("extract-tree");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("d", unpack::Entry::DIRECTORY, 0750), "",
              error));
  REQUIRE(put(extractor, makeEntry("d/f", unpack::Entry::FILE, 0644, 3),
              "abc", error));
  // The directory of a file without an entry of its own is created.
  REQUIRE(put(extractor, makeEntry("x/y/g", unpack::Entry::FILE, 04755, 1),
              "g", error));
  unpack::Entry link = makeEntry("d/l", unpack::Entry::SYMLINK, 0777);
  link.link = "f";
  REQUIRE(put(extractor, link, "", error));
  REQUIRE(extractor.finish(error));

  CHECK_EQ(contentOf(target.path + "/d/f"), "abc");
  CHECK_EQ(modeOf(target.path + "/d"), 0750u & ~platform::getUmask());
  CHECK_EQ(modeOf(target.path + "/d/f"), 0644u & ~platform::getUmask());
  // setuid is never set.
  CHECK_EQ(modeOf(target.path + "/x/y/g"), 0755u & ~platform::getUmask());
  CHECK_EQ(modeOf(target.path + "/x"), 0700u);
  char buffer[16];
  const ssize_t n =
      readlink((target.path + "/d/l").c_str(), buffer, sizeof(buffer));
  REQUIRE(n == 1);
  CHECK_EQ(std::string(buffer, 1), "f");
  CHECK(!extractor.strippedNote().empty());
}


TEST("exact modes leave out the umask and the special bits") {
  umask(027);
  Target target("extract-exact");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  extractor.setExactModes(true);
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("d", unpack::Entry::DIRECTORY, 01777), "",
              error));
  REQUIRE(put(extractor, makeEntry("d/f", unpack::Entry::FILE, 04666, 1), "x",
              error));
  // Not usable by its owner, so it is closed after what is below it.
  REQUIRE(put(extractor, makeEntry("c", unpack::Entry::DIRECTORY, 0555), "",
              error));
  REQUIRE(put(extractor, makeEntry("c/f", unpack::Entry::FILE, 0444, 1), "x",
              error));
  REQUIRE(extractor.finish(error));
  CHECK_EQ(modeOf(target.path + "/d"), 0777u);
  CHECK_EQ(modeOf(target.path + "/d/f"), 0666u);
  CHECK_EQ(modeOf(target.path + "/c"), 0555u);
  CHECK_EQ(modeOf(target.path + "/c/f"), 0444u);
  CHECK(chmod((target.path + "/c").c_str(), 0755) == 0);
}
TEST("the mode of directories that have no entry can be chosen") {
  Target target("implicit");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  extractor.setExactModes(true);
  extractor.setImplicitDirectoryMode(0751);
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("a/b/f", unpack::Entry::FILE, 0644, 1),
              "x", error));
  REQUIRE(extractor.finish(error));
  const unsigned mask = platform::getUmask();
  CHECK_EQ(modeOf(target.path + "/a"), (0751u & ~mask) | 0700u);
  CHECK_EQ(modeOf(target.path + "/a/b"), (0751u & ~mask) | 0700u);
}

TEST("hostile names and repeated names are errors") {
  Target target("extract-hostile");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));

  for (const char *name : {"../outside", "/abs", "a/../../b", "a//b"}) {
    ut::Context context(name);
    CHECK(!put(extractor, makeEntry(name, unpack::Entry::FILE, 0644, 1), "x",
               error));
  }

  CHECK(!ut::pathExists(target.path + "/../outside"));
  REQUIRE(put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 1), "x",
              error));
  CHECK(!put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 1), "y",
             error));
  CHECK(!put(extractor, makeEntry("f/g", unpack::Entry::FILE, 0644, 1), "y",
             error));
  CHECK_EQ(contentOf(target.path + "/f"), "x");
}

TEST("existing entries are kept unless replacement was asked for") {
  Target target("extract-existing");
  REQUIRE(ut::writeFile(target.path + "/f", "old"));
  REQUIRE(ut::makeDirs(target.path + "/dir"));
  const std::string outside = ut::tmpDir() + "/extract-outside";
  ut::removeAll(outside);
  REQUIRE(ut::makeDirs(outside));
  REQUIRE(ut::makeSymlink(outside, target.path + "/link"));
  std::string error;

  {
    unpack::Extractor extractor(target.root, unpack::Limits(),
                                std::vector<std::string>());
    REQUIRE(extractor.rootReady(error));
    const unpack::Entry entry = makeEntry("f", unpack::Entry::FILE, 0644, 3);
    CHECK(!extractor.checkDestination(entry, error));
    CHECK(!put(extractor, entry, "new", error));
    CHECK_EQ(contentOf(target.path + "/f"), "old");
    // A symbolic link in the path is never followed.
    CHECK(!put(extractor, makeEntry("link/x", unpack::Entry::FILE, 0644, 1),
               "x", error));
    CHECK(!ut::pathExists(outside + "/x"));
    // A directory that exists is entered and not changed.
    chmod((target.path + "/dir").c_str(), 0711);
    REQUIRE(put(extractor, makeEntry("dir", unpack::Entry::DIRECTORY, 0700),
                "", error));
    REQUIRE(put(extractor, makeEntry("dir/n", unpack::Entry::FILE, 0644, 1),
                "n", error));
    REQUIRE(extractor.finish(error));
    CHECK_EQ(modeOf(target.path + "/dir"), 0711u);
  }

  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  extractor.setReplace(true);
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 3), "new",
              error));
  CHECK_EQ(contentOf(target.path + "/f"), "new");
}

TEST("the input file is never replaced") {
  Target target("extract-input");
  REQUIRE(ut::writeFile(target.path + "/in", "input"));
  struct stat info;
  REQUIRE(stat((target.path + "/in").c_str(), &info) == 0);
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  extractor.setReplace(true);
  extractor.setInput(std::vector<unpack::FileKey>(
      1, unpack::FileKey(static_cast<uint64_t>(info.st_dev),
                         static_cast<uint64_t>(info.st_ino))));
  std::string error;
  REQUIRE(extractor.rootReady(error));
  CHECK(!put(extractor, makeEntry("in", unpack::Entry::FILE, 0644, 1), "x",
             error));
  CHECK_EQ(contentOf(target.path + "/in"), "input");
}

TEST("the limits and the selection") {
  Target target("extract-limits");
  std::string error;
  unpack::Limits limits;
  limits.maxEntries = 2;
  limits.maxBytes = 4;
  limits.maxDepth = 2;
  {
    unpack::Extractor extractor(target.root, limits,
                                std::vector<std::string>());
    REQUIRE(extractor.rootReady(error));
    REQUIRE(put(extractor, makeEntry("a", unpack::Entry::FILE, 0644, 3), "abc",
                error));
    CHECK(!put(extractor, makeEntry("b", unpack::Entry::FILE, 0644, 3), "abc",
               error));
    CHECK(!put(extractor, makeEntry("c", unpack::Entry::FILE, 0644, 1), "x",
               error));
    CHECK(!put(extractor, makeEntry("p/q/r", unpack::Entry::FILE, 0644, 1),
               "x", error));
  }

  Target selected("extract-selection");
  unpack::Extractor extractor(selected.root, unpack::Limits(),
                              std::vector<std::string>(1, "keep"));
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("keep/a", unpack::Entry::FILE, 0644, 1),
              "a", error));
  REQUIRE(put(extractor, makeEntry("other", unpack::Entry::FILE, 0644, 1),
              "o", error));
  REQUIRE(extractor.finish(error));
  CHECK(ut::pathExists(selected.path + "/keep/a"));
  CHECK(!ut::pathExists(selected.path + "/other"));

  Target missing("extract-missing");
  unpack::Extractor wanted(missing.root, unpack::Limits(),
                           std::vector<std::string>(1, "none"));
  REQUIRE(wanted.rootReady(error));
  REQUIRE(put(wanted, makeEntry("a", unpack::Entry::FILE, 0644, 1), "a",
              error));
  CHECK(!wanted.checkSelection(error));
}

namespace {

// "d0/d1/.../d<depth-1>".
std::string deepPath(size_t depth) {
  std::string path;

  for (size_t i = 0; i < depth; i++)
    path += (i ? "/d" : "d") + std::to_string(i);

  return path;
}

} // unnamed namespace

// The open ancestors are limited, and the deeper directories are opened
// again. The entries go down, come back and go to siblings.
TEST("a tree deeper than the open directories is written where it belongs") {
  Target target("extract-deep");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  const std::string deep = deepPath(80);
  const std::vector<std::string> directories = {
      deepPath(80), deepPath(31), deepPath(32), deepPath(33),
      deepPath(32) + "/x", deepPath(40) + "/y/z", deepPath(1) + "/w",
      deepPath(79) + "/s", deepPath(33) + "/x"};

  for (const std::string &directory : directories) {
    ut::Context context(directory);
    REQUIRE(put(extractor, makeEntry(directory, unpack::Entry::DIRECTORY, 0500),
                "", error));
  }

  const std::vector<std::string> files = {
      deep + "/f", deep + "/g", deepPath(33) + "/f", deepPath(34) + "/f",
      deepPath(33) + "/g", deepPath(2) + "/f", deep + "/h",
      deepPath(50) + "/f", deepPath(49) + "/f", deepPath(33) + "/x/f",
      deepPath(32) + "/x/f", "top"};

  for (const std::string &file : files) {
    ut::Context context(file);
    REQUIRE(put(extractor,
                makeEntry(file, unpack::Entry::FILE, 0644, file.size()), file,
                error));
  }

  REQUIRE(extractor.finish(error));

  for (const std::string &file : files)
    CHECK_EQ(contentOf(target.path + "/" + file), file);

  for (const std::string &directory : directories)
    CHECK_EQ(modeOf(target.path + "/" + directory),
             0500u & ~platform::getUmask());

  // Implicit directories keep their private mode.
  CHECK_EQ(modeOf(target.path + "/" + deepPath(50)), 0700u);

  for (const std::string &directory : directories)
    chmod((target.path + "/" + directory).c_str(), 0700);
}

// Modes without write or search permission are set after everything below
// them was written, also between names that sort around the '/'.
TEST("directories without permissions get their modes and times") {
  Target target("extract-closed");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  const std::vector<std::string> directories = {"a", "a-x", "a/b", "a/b/c",
                                                "a/c", "a0"};

  for (size_t i = 0; i < directories.size(); i++) {
    unpack::Entry entry = makeEntry(directories[i], unpack::Entry::DIRECTORY,
                                    i % 2 ? 0 : 0400);
    entry.hasMtime = true;
    entry.mtime = 1000000 + static_cast<int64_t>(i);
    REQUIRE(put(extractor, entry, "", error));
  }

  for (const std::string &directory : directories)
    REQUIRE(put(extractor, makeEntry(directory + "/f", unpack::Entry::FILE,
                                     0644, 1), "f", error));

  unpack::Entry link = makeEntry("a/b/l", unpack::Entry::SYMLINK, 0777);
  link.link = "f";
  REQUIRE(put(extractor, link, "", error));
  REQUIRE(extractor.finish(error));

  for (size_t i = 0; i < directories.size(); i++) {
    ut::Context context(directories[i]);
    const std::string path = target.path + "/" + directories[i];
    struct stat info;
    REQUIRE(lstat(path.c_str(), &info) == 0);
    CHECK_EQ(info.st_mode & 0777u,
             static_cast<unsigned>((i % 2 ? 0 : 0400) &
                                   ~platform::getUmask()));
    CHECK_EQ(info.st_mtime, static_cast<time_t>(1000000 + i));
    chmod(path.c_str(), 0700);
  }
}

TEST("names that differ only in case are different names") {
  Target target("extract-case");
  REQUIRE(ut::writeFile(target.path + "/probe", "x"));

  if (ut::pathExists(target.path + "/PROBE"))
    SKIP("the file system does not distinguish case");

  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  const std::vector<std::string> files = {"a/f", "A/f", "a/B/f", "a/b/f",
                                          "A/B/f", "a/f2"};

  for (const std::string &file : files)
    REQUIRE(put(extractor,
                makeEntry(file, unpack::Entry::FILE, 0644, file.size()), file,
                error));

  REQUIRE(extractor.finish(error));

  for (const std::string &file : files)
    CHECK_EQ(contentOf(target.path + "/" + file), file);
}

TEST("links out of the target are not followed while the path changes") {
  Target target("extract-outside-links");
  const std::string outside = ut::tmpDir() + "/extract-outside-links-out";
  ut::removeAll(outside);
  REQUIRE(ut::makeDirs(outside));
  REQUIRE(ut::writeFile(outside + "/f", "old"));
  REQUIRE(ut::makeDirs(target.path + "/a/b"));
  REQUIRE(ut::makeSymlink(outside, target.path + "/a/b/link"));
  REQUIRE(ut::makeSymlink(outside + "/f", target.path + "/a/file"));
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  extractor.setReplace(true);
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("a/b/c/f", unpack::Entry::FILE, 0644, 1),
              "c", error));
  // The link below the open directories is never entered.
  CHECK(!put(extractor,
             makeEntry("a/b/link/f", unpack::Entry::FILE, 0644, 1), "x",
             error));
  REQUIRE(put(extractor, makeEntry("a/file", unpack::Entry::FILE, 0644, 3),
              "new", error));
  CHECK(!put(extractor, makeEntry("a/b/link/g", unpack::Entry::FILE, 0644, 1),
             "x", error));
  REQUIRE(extractor.finish(error));
  CHECK_EQ(contentOf(outside + "/f"), "old");
  CHECK(!ut::pathExists(outside + "/g"));
  CHECK_EQ(contentOf(target.path + "/a/file"), "new");
}

// A name that was taken by a file cannot be entered as a directory later,
// also when its parent is still open.
TEST("an error in the middle leaves what was written") {
  Target target("extract-middle");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("a/b", unpack::Entry::DIRECTORY, 0500), "",
              error));
  REQUIRE(put(extractor, makeEntry("a/b/f", unpack::Entry::FILE, 0644, 1),
              "f", error));
  CHECK(!put(extractor, makeEntry("a/b/f/g", unpack::Entry::FILE, 0644, 1),
             "g", error));
  CHECK(!put(extractor, makeEntry("a/b/f", unpack::Entry::FILE, 0644, 1), "h",
             error));
  CHECK_EQ(contentOf(target.path + "/a/b/f"), "f");
  CHECK_EQ(modeOf(target.path + "/a/b"), 0700u);
  REQUIRE(put(extractor, makeEntry("a/c", unpack::Entry::FILE, 0644, 1), "c",
              error));
  CHECK_EQ(contentOf(target.path + "/a/c"), "c");
}

// The umask is read once, so this only holds in a test process of its own.
TEST("a umask that removes bits of 0600 or 0700 is lifted") {
  const std::string path = ut::tmpDir() + "/extract-umask";
  ut::removeAll(path);
  REQUIRE(ut::makeDirs(path));
  const mode_t mask = 0277;
  const mode_t old = umask(mask);

  if (platform::getUmask() != mask) {
    umask(old);
    SKIP("the umask was read before; run without --no-fork");
  }

  platform::Directory root;
  REQUIRE(root.openRoot(path));
  unpack::Extractor extractor(root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  const unpack::Entry file = makeEntry("d/e/f", unpack::Entry::FILE, 0666, 3);
  bool selected = false;
  REQUIRE(extractor.scan(file, selected, error));
  // The copy reads the first file again.
  const std::vector<unpack::Entry> copies(
      1, makeEntry("d/e/g", unpack::Entry::FILE, 0666, 3));
  REQUIRE(extractor.beginFile(file, true, copies, error));
  REQUIRE(extractor.write(reinterpret_cast<const uint8_t *>("abc"), 3,
                          error));
  REQUIRE(extractor.endFile(error));
  REQUIRE(extractor.finish(error));
  CHECK_EQ(modeOf(path + "/d/e/f"), 0400u);
  CHECK_EQ(modeOf(path + "/d/e/g"), 0400u);
  CHECK_EQ(modeOf(path + "/d/e"), 0700u);
  CHECK_EQ(umask(mask), mask);
  umask(old);
}

namespace {

struct stat statOf(const std::string &path) {
  struct stat info;
  REQUIRE(lstat(path.c_str(), &info) == 0);
  return info;
}

bool sameFile(const std::string &a, const std::string &b) {
  const struct stat first = statOf(a), second = statOf(b);
  return first.st_dev == second.st_dev && first.st_ino == second.st_ino;
}

// scan() and makeHardLink(), as a format would.
bool putLink(unpack::Extractor &extractor, const std::string &source,
             const std::string &path, std::string &error,
             uint64_t size = 1) {
  const unpack::Entry entry = makeEntry(path, unpack::Entry::FILE, 0640, size);
  bool selected = false;
  return extractor.scan(entry, selected, error) &&
         extractor.makeHardLink(source, entry, error);
}

bool feed(unpack::Extractor &extractor, const std::string &data,
          std::string &error) {
  return extractor.write(reinterpret_cast<const uint8_t *>(data.data()),
                         data.size(), error);
}

// beginSameFile() with the data in two pieces, as a format would.
bool putSame(unpack::Extractor &extractor, const unpack::Entry &source,
             const std::string &path, const std::string &data,
             std::string &error) {
  const unpack::Entry entry =
      makeEntry(path, unpack::Entry::FILE, 0600, data.size());
  bool selected = false;
  return extractor.scan(entry, selected, error) &&
         extractor.beginSameFile(source, entry, error) &&
         feed(extractor, data.substr(0, data.size() / 3), error) &&
         feed(extractor, data.substr(data.size() / 3), error) &&
         extractor.endFile(error);
}

} // unnamed namespace

TEST("a file with the same data is a hard link, one with other data is not") {
  Target target("extract-same");
  // More than one piece of 1 MiB.
  std::string data(2500000, 'a');

  for (size_t i = 0; i < data.size(); i += 777)
    data[i] = static_cast<char>(i);

  std::string last = data, first = data;
  last[last.size() - 1] ^= 1;
  first[0] ^= 1;
  unpack::Limits limits;
  // The file, two that differ and one of another size.
  limits.maxBytes = 3 * data.size() + 3;
  unpack::Extractor extractor(target.root, limits, std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  const unpack::Entry source =
      makeEntry("d/f", unpack::Entry::FILE, 0640, data.size());
  REQUIRE(put(extractor, source, data, error));
  REQUIRE(putSame(extractor, source, "d/same", data, error));
  REQUIRE(putSame(extractor, source, "new/same", data, error));
  REQUIRE(putSame(extractor, source, "last", last, error));
  REQUIRE(putSame(extractor, source, "first", first, error));
  REQUIRE(putSame(extractor, source, "short", "abc", error));
  REQUIRE(putSame(extractor, source, "over", data, error));
  REQUIRE(extractor.finish(error));

  for (const char *path : {"d/same", "new/same", "over"}) {
    ut::Context context(path);
    CHECK(sameFile(target.path + "/d/f", target.path + "/" + path));
  }

  CHECK(!sameFile(target.path + "/d/f", target.path + "/last"));
  CHECK(contentOf(target.path + "/last") == last);
  CHECK(contentOf(target.path + "/first") == first);
  CHECK_EQ(contentOf(target.path + "/short"), "abc");
  CHECK_EQ(modeOf(target.path + "/d/same"), 0640u & ~platform::getUmask());
  CHECK_EQ(modeOf(target.path + "/last"), 0600u & ~platform::getUmask());
  CHECK_CONTAINS(extractor.summary(), ", 3 hard links");
}

TEST("a file that differs counts against the limit again") {
  Target target("extract-same-limit");
  unpack::Limits limits;
  limits.maxBytes = 5;
  unpack::Extractor extractor(target.root, limits, std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  const unpack::Entry source = makeEntry("f", unpack::Entry::FILE, 0644, 3);
  REQUIRE(put(extractor, source, "abc", error));
  CHECK(!putSame(extractor, source, "g", "abd", error));
  CHECK_CONTAINS(error, "limit");
  CHECK(!ut::pathExists(target.path + "/g"));
}

TEST("a compared file with more or less data than its size is an error") {
  Target target("extract-same-size");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  const unpack::Entry source = makeEntry("f", unpack::Entry::FILE, 0644, 3);
  const unpack::Entry entry = makeEntry("g", unpack::Entry::FILE, 0644, 3);
  REQUIRE(put(extractor, source, "abc", error));
  REQUIRE(extractor.beginSameFile(source, entry, error));
  CHECK(!extractor.finish(error));
  CHECK(!feed(extractor, "abcd", error));
  CHECK_CONTAINS(error, "more data");
  REQUIRE(extractor.beginSameFile(source, entry, error));
  REQUIRE(feed(extractor, "ab", error));
  CHECK(!extractor.endFile(error));
  CHECK_CONTAINS(error, "less data");
  CHECK(!ut::pathExists(target.path + "/g"));
}

TEST("paths of a file are links, or files if its owner may not read it") {
  for (const unsigned mode : {0640u, 0200u}) {
    Target target("extract-begin-links-" + std::to_string(mode));
    unpack::Limits limits;
    limits.maxBytes = mode == 0200 ? 6 : 3;
    unpack::Extractor extractor(target.root, limits,
                                std::vector<std::string>());
    std::string error;
    REQUIRE(extractor.rootReady(error));
    const unpack::Entry one = makeEntry("one", unpack::Entry::FILE, mode, 3);
    const unpack::Entry two = makeEntry("two", unpack::Entry::FILE, mode, 3);
    REQUIRE(extractor.beginFile(one, true, std::vector<unpack::Entry>(1, two),
                                error));
    REQUIRE(feed(extractor, "abc", error));
    REQUIRE(extractor.endFile(error));
    REQUIRE(extractor.finish(error));
    CHECK_EQ(sameFile(target.path + "/one", target.path + "/two"),
             mode != 0200);
    CHECK_EQ(extractor.canLink(one), mode != 0200);
    chmod((target.path + "/two").c_str(), 0600);
    CHECK_EQ(contentOf(target.path + "/two"), "abc");
  }
}

TEST("hard links are made at the end, also below closed directories") {
  Target target("extract-hardlinks");
  unpack::Limits limits;
  // The data counts once.
  limits.maxBytes = 3;
  unpack::Extractor extractor(target.root, limits, std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("d", unpack::Entry::DIRECTORY, 0500), "",
              error));
  REQUIRE(put(extractor, makeEntry("d/e", unpack::Entry::DIRECTORY, 0500), "",
              error));
  REQUIRE(put(extractor, makeEntry("d/e/f", unpack::Entry::FILE, 0640, 3),
              "abc", error));
  REQUIRE(putLink(extractor, "d/e/f", "d/e/g", error, 3));
  REQUIRE(putLink(extractor, "d/e/f", "top", error, 3));
  // A parent without an entry of its own is created.
  REQUIRE(putLink(extractor, "d/e/f", "x/y/h", error, 3));
  REQUIRE(put(extractor, makeEntry("t", unpack::Entry::FILE, 0644, 0), "",
              error));
  REQUIRE(putLink(extractor, "t", "d/t", error, 0));
  CHECK(!ut::pathExists(target.path + "/top"));
  REQUIRE(extractor.finish(error));

  for (const char *path : {"d/e/g", "top", "x/y/h"}) {
    ut::Context context(path);
    CHECK(sameFile(target.path + "/d/e/f", target.path + "/" + path));
  }

  CHECK(sameFile(target.path + "/t", target.path + "/d/t"));
  CHECK_EQ(statOf(target.path + "/top").st_nlink, 4u);
  CHECK_EQ(contentOf(target.path + "/x/y/h"), "abc");
  CHECK_EQ(modeOf(target.path + "/top"), 0640u & ~platform::getUmask());
  CHECK_EQ(modeOf(target.path + "/d/e"), 0500u & ~platform::getUmask());
  CHECK_CONTAINS(extractor.summary(), "2 files");
  CHECK_CONTAINS(extractor.summary(), ", 4 hard links");
  CHECK_NOT_CONTAINS(extractor.summary(), "copies");
  chmod((target.path + "/d").c_str(), 0700);
  chmod((target.path + "/d/e").c_str(), 0700);
}

TEST("a hard link does not replace a name without -f and collides") {
  Target target("extract-hardlink-names");
  REQUIRE(ut::writeFile(target.path + "/old", "old"));
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 1), "x",
              error));
  CHECK(!putLink(extractor, "f", "old", error));
  CHECK_CONTAINS(error, "exists");
  CHECK(!putLink(extractor, "f", "../out", error));
  CHECK(!putLink(extractor, "../f", "g", error));
  REQUIRE(putLink(extractor, "f", "g", error));
  // The name is taken; a file with it is found when the links are made.
  REQUIRE(put(extractor, makeEntry("g", unpack::Entry::FILE, 0644, 1), "y",
              error));
  CHECK(!extractor.finish(error));
  CHECK_CONTAINS(error, "collides");
  CHECK_EQ(contentOf(target.path + "/g"), "y");
  CHECK_EQ(contentOf(target.path + "/old"), "old");
  CHECK(!ut::pathExists(target.path + "/../out"));
}

TEST("a hard link replaces files and links with -f, and follows none") {
  Target target("extract-hardlink-replace");
  const std::string outside = ut::tmpDir() + "/extract-hardlink-outside";
  ut::removeAll(outside);
  REQUIRE(ut::makeDirs(outside));
  REQUIRE(ut::writeFile(outside + "/victim", "victim"));
  REQUIRE(ut::writeFile(target.path + "/file", "old"));
  REQUIRE(ut::makeSymlink(outside + "/victim", target.path + "/soft"));
  REQUIRE(ut::makeSymlink(outside, target.path + "/dir"));
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  extractor.setReplace(true);
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 1), "x",
              error));
  REQUIRE(putLink(extractor, "f", "file", error));
  REQUIRE(putLink(extractor, "f", "soft", error));
  CHECK(!putLink(extractor, "f", "dir/l", error));
  REQUIRE(extractor.finish(error));
  CHECK(sameFile(target.path + "/f", target.path + "/file"));
  CHECK(sameFile(target.path + "/f", target.path + "/soft"));
  CHECK_EQ(contentOf(outside + "/victim"), "victim");
  CHECK_EQ(statOf(outside + "/victim").st_nlink, 1u);
  CHECK(!ut::pathExists(outside + "/l"));
  std::vector<std::string> names;
  REQUIRE(target.root.listNames(names, 1 << 20));
  CHECK_EQ(names.size(), 4u);
}

TEST("no hard link is made after an error") {
  Target target("extract-hardlink-error");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 1), "x",
              error));
  REQUIRE(putLink(extractor, "f", "g", error));
  CHECK(!put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 1), "y",
             error));
  CHECK(!ut::pathExists(target.path + "/g"));
}

// ext4 allows 65000 links to a file and the BSDs 32767; other file systems
// take them all.
TEST("a hard link that the file system refuses is a copy") {
  Target target("extract-hardlink-limit");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 1), "x",
              error));
  // Small directories, which every file system searches fast.
  const int count = 66000;
  const auto name = [](int i) {
    return "d" + std::to_string(i / 500) + "/" + std::to_string(i);
  };

  for (int i = 0; i < count; i++)
    REQUIRE(putLink(extractor, "f", name(i), error));

  REQUIRE(extractor.finish(error));
  const struct stat first = statOf(target.path + "/f");
  const std::string last = target.path + "/" + name(count - 1);
  CHECK_EQ(contentOf(last), "x");

  if (first.st_nlink < static_cast<nlink_t>(count) + 1) {
    CHECK(!sameFile(target.path + "/f", last));
    CHECK_CONTAINS(extractor.summary(), "as copies");
  } else {
    CHECK(sameFile(target.path + "/f", last));
  }

  ut::removeAll(target.path);
}

#endif
