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

#include "common/formats/extract/tree-writer.h"

#ifndef _WIN32

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <functional>
#include <map>
#include <thread>

#include <dirent.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common/formats/extract/extractor.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef unpack::Entry Entry;

struct Item {
  Item(const std::string &path, Entry::Type type, uint32_t mode,
       const std::string &data = std::string())
      : data(data), failsAt(UINT64_MAX), delay(0) {
    entry.path = path;
    entry.type = type;
    entry.hasMode = entry.hasMtime = true;
    entry.mode = mode;
    entry.mtime = 1000000000 + static_cast<int64_t>(path.size());

    if (type == Entry::FILE)
      entry.size = data.size();
    else
      entry.link = data;
  }

  Entry entry;
  std::string data;
  std::string linkSource;
  uint64_t failsAt; // read() fails for a piece that has this offset
  int delay;        // milliseconds that a read takes
  std::string closes; // a directory of the target that a read makes read-only
};

Item file(const std::string &path, const std::string &data,
          uint32_t mode = 0644) {
  return Item(path, Entry::FILE, mode, data);
}

Item directory(const std::string &path, uint32_t mode = 0755) {
  return Item(path, Entry::DIRECTORY, mode);
}

Item symbolicLink(const std::string &path, const std::string &target) {
  return Item(path, Entry::SYMLINK, 0777, target);
}

Item hardLink(const std::string &path, const std::string &source,
              uint64_t size) {
  Item item(path, Entry::FILE, 0644);
  item.linkSource = source;
  item.entry.size = size;
  return item;
}

Item unreadable(const std::string &path, uint64_t size, uint64_t at,
                int delay) {
  Item item = file(path, std::string(static_cast<size_t>(size), 'u'));
  item.failsAt = at;
  item.delay = delay;
  return item;
}

std::atomic<int> liveContents(0);
std::atomic<int> reads(0);

class Content : public unpack::FileContent {
public:
  explicit Content(const Item &item, size_t memory = 100)
      : item(item), memory(memory) {
    liveContents++;
  }

  ~Content() override { liveContents--; }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) override {
    if (item.delay != 0)
      std::this_thread::sleep_for(std::chrono::milliseconds(item.delay));

    if (!item.closes.empty())
      chmod((ut::tmpDir() + "/tree-writer/" + item.closes).c_str(), 0500);

    if (item.failsAt >= offset && item.failsAt < offset + size) {
      error = "broken data";
      return false;
    }

    std::copy(item.data.data() + offset, item.data.data() + offset + size,
              buffer);
    return true;
  }

  size_t getMemory() const override { return memory; }

  const Item item;
  const size_t memory;
};

// Collects the lines, and checks that only one thread calls it.
class Lines : public unpack::Progress {
public:
  Lines() : files(0), bytes(0), thread(std::this_thread::get_id()) {}

  void update(uint64_t newFiles, uint64_t newBytes) override {
    CHECK(std::this_thread::get_id() == thread);
    CHECK(newBytes >= bytes);
    files = newFiles;
    bytes = newBytes;
  }

  void entry(const std::string &line) override {
    CHECK(std::this_thread::get_id() == thread);
    text += line + "\n";
  }

  std::string text;
  uint64_t files, bytes;

private:
  std::thread::id thread;
};

void describe(const std::string &path, const std::string &name,
              std::string &text) {
  struct stat info;
  REQUIRE(lstat(path.c_str(), &info) == 0);
  char line[128];
  // The time of a directory that got none is the current one.
  const bool timed = info.st_mtime < 1500000000;
  snprintf(line, sizeof(line), " %o %lld %lu ",
           static_cast<unsigned>(info.st_mode),
           timed ? static_cast<long long>(info.st_mtime) : -1ll,
           S_ISDIR(info.st_mode) ? 0ul
                                 : static_cast<unsigned long>(info.st_nlink));
  text += name + line;

  if (S_ISLNK(info.st_mode)) {
    char target[256];
    const ssize_t size = readlink(path.c_str(), target, sizeof(target));
    REQUIRE(size > 0);
    text += "-> " + std::string(target, static_cast<size_t>(size)) + "\n";
  } else if (S_ISDIR(info.st_mode)) {
    text += "\n";
    // The tests of closed directories look into them.
    REQUIRE(chmod(path.c_str(), 0700) == 0);
    std::vector<std::string> names;
    DIR *dir = opendir(path.c_str());
    REQUIRE(dir != nullptr);

    while (const struct dirent *entry = readdir(dir)) {
      if (std::string(entry->d_name) != "." &&
          std::string(entry->d_name) != "..")
        names.push_back(entry->d_name);
    }

    closedir(dir);
    std::sort(names.begin(), names.end());

    for (const std::string &child : names)
      describe(path + "/" + child, name + "/" + child, text);
  } else {
    REQUIRE(chmod(path.c_str(), 0600) == 0);
    std::string content;
    REQUIRE(ut::readFile(path, content));
    text += content.size() < 64
                ? content
                : std::to_string(content.size()) + ":" +
                      std::to_string(std::hash<std::string>()(content));
    text += "\n";
  }
}

struct Setup {
  Setup() : replace(false), prepare([](const std::string &) {}) {}

  unpack::Limits limits;
  bool replace;
  std::vector<std::string> selection;
  // Fills the target before the run.
  std::function<void(const std::string &)> prepare;
};

// Everything that a run with this number of threads says and leaves.
std::string outcome(const std::vector<Item> &items, unsigned threads,
                    const Setup &setup = Setup()) {
  const std::string path = ut::tmpDir() + "/tree-writer";
  ut::removeAll(path);
  REQUIRE(ut::makeDirs(path));
  setup.prepare(path);
  std::string error, text;
  Lines lines;

  {
    platform::Directory root;
    REQUIRE(root.openRoot(path));
    unpack::Extractor extractor(root, setup.limits, setup.selection);
    extractor.setProgress(&lines);
    extractor.setReplace(setup.replace);
    REQUIRE(extractor.rootReady(error));
    extractor.startThreads(threads);
    bool done = true;

    for (const Item &item : items) {
      bool selected = false;
      done = extractor.scan(item.entry, selected, error);

      if (!done) {
        extractor.settle(error);
        break;
      }

      if (!selected)
        continue;

      if (!item.linkSource.empty())
        done = extractor.makeHardLink(item.linkSource, item.entry, error);
      else if (item.entry.type == Entry::DIRECTORY)
        done = extractor.makeDirectory(item.entry, error);
      else if (item.entry.type == Entry::SYMLINK)
        done = extractor.makeSymlink(item.entry, error);
      else
        done = extractor.writeFile(item.entry,
                                   std::make_shared<Content>(item), error);

      if (!done)
        break;
    }

    done = done && extractor.settle(error) && extractor.finish(error);
    text = done ? "done\n" : "failed: " + error + "\n";
    CHECK_EQ(done, error.empty());

    if (done)
      text += extractor.summary() + "\n" + extractor.strippedNote() + "\n" +
              std::to_string(lines.bytes) + "\n";

    const Content *const content =
        static_cast<const Content *>(extractor.getUnreadable());
    text += content != nullptr ? content->item.entry.path + "\n" : "";
    extractor.abandon(error);
  }

  CHECK_EQ(liveContents.load(), 0);
  text += lines.text;
  describe(path, "", text);
  ut::removeAll(path);
  return text;
}

// Runs the items with one thread and with several, and gives what they all
// did.
std::string sameOutcome(const std::vector<Item> &items,
                        const Setup &setup = Setup(), int repeat = 3) {
  const std::string expected = outcome(items, 1, setup);

  for (int i = 0; i < repeat; i++) {
    for (unsigned threads : {2u, 3u, 8u}) {
      ut::Context context(std::to_string(threads) + " threads");
      CHECK_EQ(outcome(items, threads, setup), expected);
    }
  }

  return expected;
}

// Several directories with files of all sizes, some without an entry of
// their own.
std::vector<Item> tree(size_t directories, size_t files) {
  std::vector<Item> items;

  for (size_t i = 0; i < directories; i++) {
    std::string name = "d" + std::to_string(i % 7);

    if (i >= 7)
      name += "/e" + std::to_string(i);

    if (i % 5 != 3)
      items.push_back(directory(name, i % 11 == 10 ? 0500 : 02755));

    for (size_t k = 0; k < files; k++) {
      const size_t size = k == 0 && i % 9 == 0 ? (2u << 20) + i : k * 700;
      items.push_back(file(name + "/f" + std::to_string(k),
                           std::string(size, static_cast<char>('a' + k % 26)),
                           k % 2 ? 0644 : 0755));
    }

    items.push_back(symbolicLink(name + "/link", "f0"));

    if (i % 4 == 0)
      items.push_back(hardLink("links/deep/h" + std::to_string(i),
                               name + "/f1", files > 1 ? 700 : 0));
  }

  return items;
}

} // unnamed namespace

TEST("a tree is the same with any number of threads") {
  const std::string text = sameOutcome(tree(60, 9));
  CHECK_CONTAINS(text, "done\nExtracted 540 files");
  CHECK_CONTAINS(text, "/d0/f0 100755 1000000005 1 2097152:");
  CHECK_CONTAINS(text, "\nd1/e8/link -> f0\n");

  // Deeper than the directories that are kept open.
  std::vector<Item> deep;
  std::string path = "top";

  for (int i = 0; i < 80; i++) {
    deep.push_back(directory(path, i % 3 ? 0755 : 0111));
    deep.push_back(file(path + "/f", path));
    path += "/n";
  }

  for (int i = 79; i > 0; i -= 7)
    deep.push_back(file("top" + deep[static_cast<size_t>(2 * i)]
                                    .entry.path.substr(3) + "/late", "x"));

  CHECK_CONTAINS(sameOutcome(deep), "done\n");
}

TEST("a directory is closed after everything below it is finished") {
  std::vector<Item> items(1, directory("closed", 0));

  for (int i = 0; i < 300; i++)
    items.push_back(directory("closed/" + std::to_string(i)));

  const std::string text = sameOutcome(items);
  CHECK_CONTAINS(text, "/closed 40000 1000000006 0 \n");
  CHECK_CONTAINS(text, "/closed/299 40755 1000000010 0 \n");
}

TEST("more operations than may wait are written with several threads") {
  std::vector<Item> items;

  for (int i = 0; i < 300; i++) {
    const std::string name = "d" + std::to_string(i);
    items.push_back(directory(name));

    for (int k = 0; k < 40; k++)
      items.push_back(file(name + "/" + std::to_string(k), "x"));
  }

  CHECK_CONTAINS(sameOutcome(items, Setup(), 1), "done\nExtracted 12000");
}

// The first unreadable file in the order of the entries is the error, however
// long it takes, and nothing after it stays.
TEST("the first error wins, and nothing after it stays") {
  std::vector<Item> items = tree(30, 6);
  std::vector<size_t> places;

  for (size_t i = 0; i < items.size(); i++) {
    if (items[i].entry.type == Entry::FILE && items[i].linkSource.empty() &&
        items[i].entry.size != 0 && i % 23 == 5)
      places.push_back(i);
  }

  REQUIRE(places.size() > 4);

  for (size_t i = 0; i + 2 < places.size(); i++) {
    ut::Context context(items[places[i]].entry.path);
    std::vector<Item> broken = items;
    const std::string path = items[places[i]].entry.path;
    // The later ones fail at once.
    broken[places[i]] = unreadable(path, 1000, 10, 20);
    broken[places[i + 1]].failsAt = 0;
    broken[places[i + 2]].failsAt = 0;
    const std::string text = sameOutcome(broken, Setup(), 1);
    CHECK_CONTAINS(text, "failed: cannot read '" + path +
                             "': broken data\n" + path + "\n");
    CHECK_NOT_CONTAINS(text, "\n/" + items[places[i + 1]].entry.path + " ");
    CHECK_NOT_CONTAINS(text, "\n/" + path + " ");
  }

  // In a later piece of a large file, which is removed.
  std::vector<Item> large(1, directory("d"));
  large.push_back(unreadable("d/large", 5u << 20, 4u << 20, 5));

  for (int i = 0; i < 100; i++)
    large.push_back(file("e" + std::to_string(i % 9) + "/x/" +
                             std::to_string(i), "after"));

  const std::string text = sameOutcome(large);
  CHECK_CONTAINS(text, "failed: cannot read 'd/large': broken data");
  CHECK_NOT_CONTAINS(text, "after");
  CHECK_NOT_CONTAINS(text, "/e0");
}

TEST("a file that cannot be removed after an error is named") {
  if (geteuid() == 0)
    SKIP("root can remove it");

  // In a directory of this run, and in one that existed.
  std::vector<Item> items(1, unreadable("new/x", 10, 0, 0));
  items[0].closes = "new";
  CHECK_CONTAINS(sameOutcome(items),
                 "failed: cannot read 'new/x': broken data; cannot remove "
                 "'x': ");
  Setup setup;
  setup.prepare = [](const std::string &path) {
    REQUIRE(ut::makeDirs(path + "/old"));
  };
  items[0] = unreadable("old/x", 10, 0, 0);
  items[0].closes = "old";
  CHECK_CONTAINS(sameOutcome(items, setup),
                 "failed: cannot read 'old/x': broken data; cannot remove "
                 "'x': ");
}

TEST("an error of a check comes after those of the entries before it") {
  std::vector<Item> items(1, unreadable("a/slow", 100, 0, 30));
  items.push_back(file("../out", "x"));
  CHECK_CONTAINS(sameOutcome(items), "failed: cannot read 'a/slow'");

  // The name of a link that cannot be stored.
  items[1] = symbolicLink("b", "");
  CHECK_CONTAINS(sameOutcome(items), "failed: cannot read 'a/slow'");
  items[0].failsAt = UINT64_MAX;
  const std::string text = sameOutcome(items);
  CHECK_CONTAINS(text, "failed: 'b': the symbolic link target is empty");
  CHECK_CONTAINS(text, "/a/slow ");
}

TEST("collisions in directories that are written at once are found") {
  std::vector<Item> items;

  for (const char *name : {"a", "b", "c", "d"}) {
    items.push_back(directory(name));

    for (int i = 0; i < 50; i++)
      items.push_back(file(std::string(name) + "/" + std::to_string(i), name));
  }

  // 'c' has a name twice, and so has 'b', later in the archive.
  std::vector<Item> twice = items;
  twice.push_back(file("c/7", "second"));
  twice.push_back(file("b/7", "second"));
  twice.push_back(file("a/new", "x"));
  std::string text = sameOutcome(twice);
  CHECK_CONTAINS(text, "failed: 'c/7' collides with another entry");
  CHECK_CONTAINS(text, "/b/7 100644 1000000003 1 b\n");
  CHECK_CONTAINS(text, "/c/7 100644 1000000003 1 c\n");
  CHECK_NOT_CONTAINS(text, "second");
  CHECK_NOT_CONTAINS(text, "/a/new");

  // A directory where a file is, and the other way round.
  std::vector<Item> kinds = items;
  kinds.push_back(file("d/9/below", "x"));
  kinds.push_back(directory("a/3"));
  CHECK_CONTAINS(sameOutcome(kinds), "failed: 'd/9' collides");
  kinds[kinds.size() - 2] = directory("b/new/deep");
  CHECK_CONTAINS(sameOutcome(kinds), "failed: 'a/3' collides");
  kinds.back() = file("b/new", "x");
  CHECK_CONTAINS(sameOutcome(kinds), "failed: 'b/new' collides");
  kinds.back() = directory("b/new/deep");
  CHECK_CONTAINS(sameOutcome(kinds), "in the archive twice");

  // Links take their names at the end.
  std::vector<Item> links = items;
  links.push_back(symbolicLink("c/8", "x"));
  links.push_back(symbolicLink("a/8", "x"));
  links.push_back(symbolicLink("d/free", "x"));
  text = sameOutcome(links);
  CHECK_CONTAINS(text, "failed: 'c/8' collides");
  CHECK_NOT_CONTAINS(text, "/d/free");
  links = items;
  links.push_back(symbolicLink("c/free", "x"));
  links.push_back(symbolicLink("d/free/x", "x"));
  links.push_back(file("d/free", "x"));
  CHECK_CONTAINS(sameOutcome(links), "failed: 'd/free' collides");

  // Whether these are one name is up to the file system; the first one stays.
  std::vector<Item> spellings = items;
  spellings.push_back(directory("a/Sub"));
  spellings.push_back(directory("b/\xc3\xa4"));
  spellings.push_back(file("b/a\xcc\x88/f", "x"));
  spellings.push_back(file("a/sub/f", "x"));
  text = sameOutcome(spellings);
  CHECK(text.find("done\n") == 0 ||
        text.find("' collides") != std::string::npos);
}

TEST("the limits hold for all threads together") {
  std::vector<Item> items;
  uint64_t total = 0;

  for (int i = 0; i < 200; i++) {
    const std::string data(static_cast<size_t>(100 + i), 'x');
    items.push_back(file("d" + std::to_string(i % 16) + "/" +
                             std::to_string(i), data));
    total += data.size();
  }

  Setup setup;
  setup.limits.maxBytes = total;
  CHECK_CONTAINS(sameOutcome(items, setup), "done\n");
  setup.limits.maxBytes = total - 1;
  std::string text = sameOutcome(items, setup);
  CHECK_CONTAINS(text, "failed: 'd7/199' would make the output larger");
  CHECK_CONTAINS(text, "/d6/198 ");
  CHECK_NOT_CONTAINS(text, "/d7/199 ");
  // Two files reach it in two directories: the first is the error.
  setup.limits.maxBytes = total - 300;
  CHECK_CONTAINS(sameOutcome(items, setup), "failed: 'd6/198' would");

  setup.limits = unpack::Limits();
  setup.limits.maxEntries = 150;
  text = sameOutcome(items, setup);
  CHECK_CONTAINS(text, "failed: the archive has more than 150 entries");
  CHECK_CONTAINS(text, "/d5/149 ");

  setup.limits = unpack::Limits();
  // The names of 16 directories, each with 64 bytes more.
  setup.limits.maxRetainedBytes = 10 * 2 + 6 * 3 + 16 * 64 - 1;
  CHECK_CONTAINS(sameOutcome(items, setup), "failed: the archive has too many");
  setup.limits.maxRetainedBytes++;
  CHECK_CONTAINS(sameOutcome(items, setup), "done\n");

  // Also those of directories that have no entry.
  items.assign(1, file("p/a/b/f", "x"));
  items.push_back(file("p/x/y/f", "x"));
  setup.limits.maxRetainedBytes = 1 + 2 * 3 + 2 * 5 + 5 * 64 - 1;
  CHECK_CONTAINS(sameOutcome(items, setup), "failed: the archive has too many");
  setup.limits.maxRetainedBytes++;
  CHECK_CONTAINS(sameOutcome(items, setup), "done\n");
}

TEST("a target with content is the same with any number of threads") {
  Setup setup;
  setup.prepare = [](const std::string &path) {
    REQUIRE(ut::makeDirs(path + "/old/below"));

    for (int i = 0; i < 40; i++) {
      const std::string name = path + "/old/" + std::to_string(i);
      REQUIRE(ut::writeFile(name, "old", 0600));
      const struct timespec times[2] = {{1000, 0}, {1000, 0}};
      REQUIRE(utimensat(AT_FDCWD, name.c_str(), times, 0) == 0);
    }

    REQUIRE(ut::makeSymlink("0", path + "/old/link"));
  };
  std::vector<Item> items(1, directory("old", 0711));

  for (int i = 0; i < 40; i++) {
    items.push_back(file("old/" + std::to_string(i),
                         std::string(static_cast<size_t>(i + 100), 'n')));
    items.push_back(file("old/below/n" + std::to_string(i), "new"));
    items.push_back(file("old/fresh/" + std::to_string(i % 4) + "/" +
                             std::to_string(i), "fresh"));
  }

  items.push_back(file("old/link", "file"));
  CHECK_CONTAINS(sameOutcome(items, setup), "failed: 'old/0' exists");
  setup.replace = true;
  const std::string text = sameOutcome(items, setup);
  CHECK_CONTAINS(text, "done\n");
  CHECK_CONTAINS(text, "\nold/39 (replaced)\n");

  // After an error the old entries are there, and no temporary name is left.
  std::vector<Item> broken = items;
  broken[52] = unreadable(broken[52].entry.path, 2000, 0, 20);
  const std::string left = sameOutcome(broken, setup);
  CHECK_CONTAINS(left, "failed: cannot read 'old/17': broken data");
  CHECK_CONTAINS(left, "/old/16 100644 ");
  CHECK_CONTAINS(left, "/old/17 100600 1000 1 old\n");
  CHECK_CONTAINS(left, "/old/39 100600 1000 1 old\n");
  CHECK_NOT_CONTAINS(left, ".xc-unpack");

  // The same name twice, and a name below a link of the target.
  broken = items;
  broken.push_back(file("old/3", "again"));
  CHECK_CONTAINS(sameOutcome(broken, setup), "failed: 'old/3' collides");
  broken = items;
  broken.insert(broken.begin() + 60, file("old/link/x", "x"));
  CHECK_CONTAINS(sameOutcome(broken, setup), "it is not followed");
}

// The content of a large file is written apart from its directory. Another
// thread can be done with it, and the caller can free it, before the thread
// of the directory goes on. ThreadSanitizer always sees that, the address
// sanitizer sometimes.
TEST("a directory that rests often keeps only a few records") {
  const std::string path = ut::tmpDir() + "/tree-writer-resting";
  ut::removeAll(path);
  REQUIRE(ut::makeDirs(path + "/d"));
  platform::Directory root;
  REQUIRE(root.openRoot(path));
  const std::unique_ptr<unpack::TreeWriter> writer =
      unpack::TreeWriter::create(root, 2, nullptr);

  if (!writer)
    SKIP("no threads");

  unpack::TreeWriter::Node *const node = writer->addDirectory("d");
  std::string error;

  // Waiting after each file lets the directory rest every time.
  for (int i = 0; i < 500; i++) {
    const Item item = file("d/" + std::to_string(i), "x");
    writer->makeFile(*node, item.entry.path, item.entry,
                     std::make_shared<Content>(item), "");
    REQUIRE(writer->settle(error));
  }

  CHECK(writer->getRestingCount() <= 18);
  ut::removeAll(path);
}

TEST("a large file can be finished before its directory goes on") {
  const std::string path = ut::tmpDir() + "/tree-writer-large";
  const Item large = unreadable("large/x", (256u << 10) + 1, 0, 0);

  for (int i = 0; i < 50; i++) {
    ut::removeAll(path);
    REQUIRE(ut::makeDirs(path));
    platform::Directory root;
    std::string error;
    REQUIRE(root.openRoot(path));
    unpack::Extractor extractor(root, unpack::Limits(),
                                std::vector<std::string>());
    REQUIRE(extractor.rootReady(error));
    extractor.startThreads(4);

    // These keep the other threads awake.
    for (int k = 0; k < 40; k++) {
      const Item small = file("d" + std::to_string(k), "x");
      Entry entry = small.entry;
      entry.path += "/x";
      REQUIRE(extractor.writeFile(entry, std::make_shared<Content>(small),
                                  error));
    }

    extractor.writeFile(large.entry, std::make_shared<Content>(large), error);
    CHECK(!extractor.settle(error));
    CHECK_CONTAINS(error, "cannot read 'large/x': broken data");
  }

  ut::removeAll(path);
}

TEST("a link that fails on a thread keeps later links of an old directory") {
  Setup setup;
  setup.replace = true;
  setup.prepare = [](const std::string &path) {
    REQUIRE(ut::makeDirs(path + "/old"));
    REQUIRE(ut::makeSymlink("before", path + "/old/link"));
  };
  std::vector<Item> items(1, file("new/x", "file"));
  items.push_back(symbolicLink("old/first", "x"));
  items.push_back(symbolicLink("new/x", "x"));
  items.push_back(symbolicLink("old/link", "after"));
  items.push_back(symbolicLink("old/fresh", "after"));
  const std::string text = sameOutcome(items, setup);
  CHECK_CONTAINS(text, "failed: 'new/x' collides");
  CHECK_CONTAINS(text, "-> before\n");
  CHECK_CONTAINS(text, "/old/first ");
  CHECK_NOT_CONTAINS(text, "after");
}

TEST("a file is written while another one waits for its data") {
  // Each content waits until the other is read, so one thread would hang.
  struct Both {
    Both() : reading(0) {}
    std::atomic<int> reading;
  } both;

  class Meeting : public unpack::FileContent {
  public:
    explicit Meeting(Both &both) : both(both) {}

    bool read(uint64_t, uint8_t *buffer, size_t size,
              std::string &error) override {
      both.reading++;

      for (int i = 0; i < 10000 && both.reading.load() < 2; i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));

      std::fill(buffer, buffer + size, 'x');
      error = "alone";
      return both.reading.load() >= 2;
    }

    size_t getMemory() const override { return 0; }

  private:
    Both &both;
  };

  // In two directories, and two large files of one directory.
  const Entry pairs[][2] = {
      {file("a/x", "1").entry, file("b/y", "2").entry},
      {file("c/x", std::string(1u << 20, 'x')).entry,
       file("c/y", std::string(1u << 20, 'x')).entry}};

  for (const Entry (&pair)[2] : pairs) {
    both.reading = 0;
    const std::string path = ut::tmpDir() + "/tree-meeting";
    ut::removeAll(path);
    REQUIRE(ut::makeDirs(path));
    platform::Directory root;
    REQUIRE(root.openRoot(path));
    unpack::Extractor extractor(root, unpack::Limits(),
                                std::vector<std::string>());
    std::string error;
    REQUIRE(extractor.rootReady(error));
    extractor.startThreads(2);

    for (const Entry &entry : pair)
      CHECK(extractor.writeFile(entry, std::make_shared<Meeting>(both),
                                error));

    CHECK(extractor.finish(error));
    CHECK_EQ(error, "");
  }
}

TEST("what waits is limited in memory") {
  const std::string path = ut::tmpDir() + "/tree-memory";
  ut::removeAll(path);
  REQUIRE(ut::makeDirs(path));
  platform::Directory root;
  REQUIRE(root.openRoot(path));
  unpack::Extractor extractor(root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  extractor.startThreads(2);

  for (int i = 0; i < 20; i++) {
    Item item = file("d" + std::to_string(i) + "/f", "x");
    item.delay = 1;
    REQUIRE(extractor.writeFile(
        item.entry, std::make_shared<Content>(item, 20u << 20), error));
    CHECK(liveContents.load() <= 3);
  }

  // One that is above the limit alone is still written.
  REQUIRE(extractor.writeFile(
      file("huge", "x").entry,
      std::make_shared<Content>(file("huge", "x"), 1u << 30), error));
  CHECK(extractor.finish(error));
}

TEST("what waits is limited in number, and stops after an error") {
  // Fails, or gives its first piece, when many others wait. The later pieces
  // take a while.
  class Late : public unpack::FileContent {
  public:
    explicit Late(bool fails) : fails(fails) {}

    bool read(uint64_t, uint8_t *buffer, size_t size,
              std::string &error) override {
      for (int i = 0; i < 60000 && liveContents.load() < 8000; i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));

      if (!fails) {
        reads++;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
      }

      std::fill(buffer, buffer + size, 'x');
      error = "late";
      return !fails;
    }

    size_t getMemory() const override { return 0; }

  private:
    const bool fails;
  };

  const std::string path = ut::tmpDir() + "/tree-number";
  ut::removeAll(path);
  REQUIRE(ut::makeDirs(path));
  platform::Directory root;
  REQUIRE(root.openRoot(path));
  unpack::Extractor extractor(root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  extractor.startThreads(2);
  REQUIRE(extractor.writeFile(file("a/late", "x").entry,
                              std::make_shared<Late>(true), error));
  // Would take a minute.
  Entry large = file("b/large", "").entry;
  large.size = 600u << 20;
  reads = 0;
  REQUIRE(extractor.writeFile(large, std::make_shared<Late>(false), error));
  int most = 0;

  for (int i = 0; i < 20000; i++) {
    const Item item =
        file("c" + std::to_string(i % 50) + "/" + std::to_string(i), "");
    most = std::max(most, liveContents.load());

    if (!extractor.writeFile(item.entry, std::make_shared<Content>(item),
                             error))
      break;
  }

  CHECK(!extractor.settle(error));
  CHECK_CONTAINS(error, "cannot read 'a/late'");
  CHECK(most >= 8000);
  CHECK(most <= 8200);
  CHECK(reads.load() < 100);
  CHECK(!ut::pathExists(path + "/b"));
}

TEST("a low descriptor limit gives the same tree") {
  int used = 0;

  for (int i = 0; i < 1024; i++)
    used += fcntl(i, F_GETFD) != -1;

  struct rlimit old;
  REQUIRE(getrlimit(RLIMIT_NOFILE, &old) == 0);
  std::vector<Item> items = tree(200, 3);
  // Replaced files in many existing directories hold handles of them.
  Setup setup;
  setup.replace = true;
  setup.prepare = [](const std::string &path) {
    for (int i = 0; i < 150; i++) {
      const std::string name = path + "/old" + std::to_string(i);
      REQUIRE(ut::makeDirs(name));
      REQUIRE(ut::writeFile(name + "/f", "old", 0600));
    }
  };

  for (int i = 0; i < 150; i++)
    items.push_back(file("old" + std::to_string(i) + "/f", "new"));

  // Files that are open until their content was read.
  for (int i = 0; i < 300; i++) {
    items.push_back(file("top" + std::to_string(i), "x"));
    items.back().delay = 1;
  }

  const std::string expected = outcome(items, 1, setup);

  // Below the first no thread is started; the second allows two.
  for (int limit : {60, 130, 160, 250}) {
    ut::Context context("limit " + std::to_string(limit));
    struct rlimit low = old;
    low.rlim_cur = static_cast<rlim_t>(limit);
    REQUIRE(setrlimit(RLIMIT_NOFILE, &low) == 0);
    const std::string text = outcome(items, 8, setup);
    REQUIRE(setrlimit(RLIMIT_NOFILE, &old) == 0);
    CHECK_EQ(text, expected);
  }

  int after = 0;

  for (int i = 0; i < 1024; i++)
    after += fcntl(i, F_GETFD) != -1;

  CHECK_EQ(after, used);
}

TEST("the targets of waiting symbolic links count against the limit") {
  platform::Directory root;
  const std::string path = ut::tmpDir() + "/links";
  REQUIRE(ut::makeDirs(path + "/d"));
  REQUIRE(root.openRoot(path));
  Lines lines;
  // 100 targets of 1000 bytes are above the limit, the rest of the
  // operations is far below it.
  const std::unique_ptr<unpack::TreeWriter> writer =
      unpack::TreeWriter::create(root, 2, &lines, 100 * 1000);
  REQUIRE(writer != nullptr);
  unpack::TreeWriter::Node *const node = writer->addDirectory("d");

  for (int i = 0; i < 100; i++) {
    const std::string name = "d/" + std::to_string(i);
    writer->makeSymlink(*node, name,
                        symbolicLink(name, std::string(1000, 't')).entry,
                        name);
  }

  // Lines arrive before settle() only if the writer had to wait.
  CHECK(!lines.text.empty());
  std::string error;
  CHECK(writer->settle(error));
  CHECK_EQ(std::count(lines.text.begin(), lines.text.end(), '\n'), 100);
}

// Lifting the umask changes it for the whole process.
TEST("no thread writes with a umask that removes owner bits") {
  const mode_t old = umask(0277);

  if (platform::getUmask() != 0277) {
    umask(old);
    SKIP("the umask was read before; run without --no-fork");
  }

  platform::Directory root;
  CHECK(unpack::TreeWriter::create(root, 8, nullptr) == nullptr);
  umask(old);
}

#endif // _WIN32
