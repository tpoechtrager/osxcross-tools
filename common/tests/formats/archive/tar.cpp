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

#include "common/formats/archive/tar.h"

#include <algorithm>
#include <cstring>
#include <sstream>

#include "common/base/util/file.h"
#include "common/tests/harness/python.h"
#include "common/tests/harness/sinks.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// The content of a test file: a pattern that depends on the index.
Bytes pattern(size_t index, size_t size) {
  Bytes data(size);

  for (size_t i = 0; i < size; i++)
    data[i] = static_cast<uint8_t>((i * 7 + index * 13 + (i >> 8)) & 255);

  return data;
}

struct Item {
  archive::TarEntry entry;
  bool hasData;
};

const char *typeName(archive::TarEntry::Type type) {
  switch (type) {
  case archive::TarEntry::FILE:
    return "file";
  case archive::TarEntry::DIRECTORY:
    return "dir";
  case archive::TarEntry::SYMLINK:
    return "symlink";
  default:
    return "hardlink";
  }
}

archive::TarEntry file(const std::string &path, uint64_t size) {
  archive::TarEntry entry;
  entry.path = path;
  entry.size = size;
  entry.mtime = 1700000000;
  entry.mode = 0644;
  return entry;
}

// One line of the specification for the Python script that reads the
// archive: type, path, link, mode, uid, gid, user, group, mtime, size and
// the file with the expected data ("-" for none).
std::string specLine(const archive::TarEntry &entry,
                     const std::string &dataFile) {
  std::ostringstream line;
  std::string path = entry.path;

  if (entry.type == archive::TarEntry::DIRECTORY && path.back() != '/')
    path += '/';

  line << typeName(entry.type) << '\t' << path << '\t' << entry.link << '\t'
       << std::oct << (entry.mode & 07777) << std::dec << '\t' << entry.uid
       << '\t' << entry.gid << '\t' << entry.user << '\t' << entry.group
       << '\t' << entry.mtime << '\t'
       << (entry.type == archive::TarEntry::FILE ? entry.size : 0) << '\t'
       << dataFile << '\n';
  return line.str();
}

// Reads the archive with Python's tarfile and compares every member with the
// specification: type, path, link target, mode, owner, time, size and data.
const char *const VerifyScript =
    "import sys, tarfile\n"
    "tf = tarfile.open(sys.argv[1], 'r:')\n"
    "spec = open(sys.argv[2], encoding='utf-8').read().split('\\n')[:-1]\n"
    "members = tf.getmembers()\n"
    "assert len(members) == len(spec), (len(members), len(spec))\n"
    "for m, line in zip(members, spec):\n"
    "    (kind, path, link, mode, uid, gid, user, group, mtime, size,\n"
    "     data) = line.split('\\t')\n"
    "    ok = {'file': m.isreg, 'dir': m.isdir, 'symlink': m.issym,\n"
    "          'hardlink': m.islnk}[kind]()\n"
    "    assert ok, (path, kind, m.type)\n"
    "    assert m.name == path.rstrip('/'), (m.name, path)\n"
    "    assert m.linkname == link, (path, m.linkname, link)\n"
    "    assert m.mode == int(mode, 8), (path, oct(m.mode), mode)\n"
    "    assert (m.uid, m.gid) == (int(uid), int(gid)), path\n"
    "    assert (m.uname, m.gname) == (user, group), path\n"
    "    assert m.mtime == int(mtime), (path, m.mtime, mtime)\n"
    "    assert m.size == int(size), (path, m.size, size)\n"
    "    if data != '-':\n"
    "        assert tf.extractfile(m).read() == open(data, 'rb').read(), path\n"
    "print('verified', len(members))\n";

// Writes the entries, with the data of the files from the pattern, into
// <name>.tar in the test directory, and checks the result with Python's
// tarfile, GNU tar and bsdtar (if they are installed).
void writeAndVerify(const std::string &name, std::vector<Item> items,
                    bool sparse, bool readData = true, bool tools = true) {
  const std::string tarPath = ut::tmpDir() + "/" + name + ".tar";
  std::string spec;
  std::string error;
  {
    harness::FileSink sink(tarPath, sparse);
    REQUIRE(sink.opened());
    archive::TarWriter writer(sink);

    for (size_t i = 0; i < items.size(); i++) {
      archive::TarEntry &entry = items[i].entry;
      std::string dataFile = "-";
      REQUIRE(writer.begin(entry, error));

      if (items[i].hasData && entry.size != 0) {
        Bytes data = pattern(i, static_cast<size_t>(entry.size));
        REQUIRE(writer.write(data.data(), data.size(), error));

        if (readData) {
          dataFile = ut::tmpDir() + "/" + name + "-" + std::to_string(i);
          REQUIRE(util::writeFile(dataFile, data));
        }
      } else if (entry.type == archive::TarEntry::FILE && entry.size != 0) {
        // Zeros, in pieces, for a file that is too large to keep in memory.
        Bytes zeros(1 << 20);
        uint64_t left = entry.size;

        while (left != 0) {
          size_t step = static_cast<size_t>(
              std::min<uint64_t>(left, zeros.size()));
          REQUIRE(writer.write(zeros.data(), step, error));
          left -= step;
        }
      }

      REQUIRE(writer.end(error));
      spec += specLine(entry, dataFile);
    }

    REQUIRE(writer.finish(error));
    CHECK_EQ(writer.bytesWritten() % 512, 0u);
    REQUIRE(sink.close());
  }

  const std::string specPath = ut::tmpDir() + "/" + name + ".spec";
  REQUIRE(util::writeFile(specPath, Bytes(spec.begin(), spec.end())));
  const ut::RunResult python =
      harness::runPython(VerifyScript, {tarPath, specPath});
  CHECK_CONTAINS(python.out, "verified " + std::to_string(items.size()));

  // GNU tar and bsdtar list the same paths, in the same order.
  std::string expected;

  for (const Item &item : items) {
    expected += item.entry.path;

    if (item.entry.type == archive::TarEntry::DIRECTORY &&
        item.entry.path.back() != '/')
      expected += '/';

    expected += '\n';
  }

  for (const char *tool : {"tar", "bsdtar"}) {
#ifdef __APPLE__
    // The bsdtar of macOS lists names in decomposed Unicode.
    break;
#endif
    if (!tools)
      break;

    std::string wanted = expected;
#ifdef __OpenBSD__
    // The tar of OpenBSD lists directories without the slash and refuses
    // negative times and pax records of names of 5000 bytes.
    if (std::string(tool) == "tar") {
      if (std::any_of(items.begin(), items.end(), [](const Item &item) {
            return item.entry.mtime < 0 || item.entry.path.size() > 4096 ||
                   item.entry.link.size() > 4096;
          }))
        continue;

      for (size_t pos; (pos = wanted.find("/\n")) != std::string::npos;)
        wanted.erase(pos, 1);
    }
#endif

    // The paths are UTF-8; without a locale for it the tools quote or refuse
    // them.
    const ut::RunResult listing = ut::runProcess(
        {tool, "-tf", tarPath},
        {"PATH=/usr/bin:/bin:/usr/sbin", "LC_ALL=C.UTF-8"}, std::string(),
        ut::tmpDir(), 5 * ut::DefaultTimeoutSeconds);

    if (listing.exitCode == 127)
      continue;

    ut::Context context(tool);
    CHECK_EQ(listing.exitCode, 0);
    CHECK_EQ(listing.out, wanted);
    CHECK_EQ(listing.err, "");
  }
}

std::string repeat(const std::string &text, size_t count) {
  std::string out;

  for (size_t i = 0; i < count; i++)
    out += text;

  return out;
}

} // unnamed namespace

// The header of a plain file is the one that Python's tarfile writes in the
// ustar format (bytes made by tarfile.TarInfo.tobuf for these fields).
TEST("a tar header is what Python's tarfile writes for a plain file") {
  harness::requirePython();
  compress::MemorySink sink;
  archive::TarWriter writer(sink);
  archive::TarEntry entry = file("a.txt", 5);
  entry.uid = 1000;
  entry.gid = 1001;
  entry.user = "user";
  entry.group = "grp";
  std::string error;
  REQUIRE(writer.begin(entry, error));
  REQUIRE(writer.write(reinterpret_cast<const uint8_t *>("hello"), 5, error));
  REQUIRE(writer.end(error));
  REQUIRE(writer.finish(error));
  CHECK_EQ(sink.bytes.size(), 512u + 512u + 1024u);

  const ut::RunResult python = harness::runPython(
      "import sys, tarfile\n"
      "t = tarfile.TarInfo('a.txt')\n"
      "t.mode = 0o644; t.uid = 1000; t.gid = 1001; t.uname = 'user'\n"
      "t.gname = 'grp'; t.mtime = 1700000000; t.size = 5\n"
      "sys.stdout.write((t.tobuf(format=tarfile.USTAR_FORMAT) + b'hello' +\n"
      "                  bytes(507) + bytes(1024)).hex())\n");
  std::string hex;

  for (uint8_t byte : sink.bytes) {
    static const char Digits[] = "0123456789abcdef";
    hex += Digits[byte >> 4];
    hex += Digits[byte & 15];
  }

  CHECK_EQ(python.out, hex);
}

TEST("tar entries of every kind are read back by tar tools") {
  harness::requirePython();
  std::vector<Item> items;

  Item item;
  item.hasData = true;
  item.entry = file("a.txt", 5);
  items.push_back(item);
  item.entry = file("empty", 0);
  items.push_back(item);
  item.entry = file("block-511", 511);
  items.push_back(item);
  item.entry = file("block-512", 512);
  items.push_back(item);
  item.entry = file("block-513", 513);
  items.push_back(item);
  item.entry = file("big", 300000);
  items.push_back(item);

  item.hasData = false;
  item.entry = archive::TarEntry();
  item.entry.type = archive::TarEntry::DIRECTORY;
  item.entry.path = "dir";
  item.entry.mode = 0755;
  item.entry.mtime = 1600000000;
  items.push_back(item);
  item.entry.path = "dir/sub/";
  items.push_back(item);

  item.entry = archive::TarEntry();
  item.entry.type = archive::TarEntry::SYMLINK;
  item.entry.path = "dir/link";
  item.entry.link = "../a.txt";
  item.entry.mode = 0777;
  items.push_back(item);
  item.entry.path = "dir/dangling";
  item.entry.link = "does/not/exist";
  items.push_back(item);

  item.entry = archive::TarEntry();
  item.entry.type = archive::TarEntry::HARDLINK;
  item.entry.path = "dir/hard";
  item.entry.link = "a.txt";
  item.entry.mode = 0644;
  items.push_back(item);

  writeAndVerify("kinds", items, false);
}

TEST("tar entries with unusual modes, owners and times") {
  harness::requirePython();
  std::vector<Item> items;
  Item item;
  item.hasData = true;

  const uint32_t modes[] = {0, 0100, 0400, 0444, 0755, 04755, 02755, 01777,
                            07777, 0666};

  for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
    item.entry = file("mode-" + std::to_string(i), 3);
    item.entry.mode = modes[i];
    items.push_back(item);
  }

  struct Owner {
    uint64_t uid, gid;
    const char *user, *group;
  };
  const Owner owners[] = {
      {0, 0, "", ""},
      {1000, 1000, "tester", "users"},
      {07777777, 07777777, "max-octal", "max-octal"},
      {010000000, 010000000, "past-octal", "past-octal"},
      {4294967295u, 4294967295u, "uint32", "uint32"},
      {1, 2, "31-bytes-user-name-123456789012",
       "31-bytes-group-name-12345678901"},
      {1, 2, "32-bytes-user-name-1234567890123",
       "32-bytes-group-name-123456789012"},
      {1, 2, "this-user-name-has-more-than-31-bytes",
       "this-group-name-has-more-than-31-bytes"},
      {1, 2, "\xc3\xbcser-with-\xe2\x82\xac", "gr\xc3\xb6up"},
  };

  for (size_t i = 0; i < sizeof(owners) / sizeof(owners[0]); i++) {
    item.entry = file("owner-" + std::to_string(i), 1);
    item.entry.uid = owners[i].uid;
    item.entry.gid = owners[i].gid;
    item.entry.user = owners[i].user;
    item.entry.group = owners[i].group;
    items.push_back(item);
  }

  const int64_t times[] = {0, 1, 1700000000, 077777777777ll,
                           077777777777ll + 1, 4000000000ll, 99999999999ll,
                           -1, -86400ll * 365 * 10, -99999999999ll};

  for (size_t i = 0; i < sizeof(times) / sizeof(times[0]); i++) {
    item.entry = file("time-" + std::to_string(i), 1);
    item.entry.mtime = times[i];
    items.push_back(item);
  }

  writeAndVerify("modes", items, false);

  // GNU tar only reads ids of 32 bits; Python and bsdtar read more.
  items.clear();
  item.entry = file("owner-huge", 1);
  item.entry.uid = 0x7fffffffffffull;
  item.entry.gid = 0x123456789ull;
  items.push_back(item);
  writeAndVerify("ids", items, false, true, false);
}

TEST("tar paths of every length") {
  harness::requirePython();
  std::vector<Item> items;
  Item item;
  item.hasData = true;

  const std::string name99(99, 'n');
  const std::string name100(100, 'n');
  const std::string name101(101, 'n');
  const std::string dir154(154, 'd');
  const std::string dir155(155, 'd');
  const std::string dir156(156, 'd');

  const std::string paths[] = {
      name99,
      name100,
      // Too long for the name, split at a '/' (prefix of 1 to 155 bytes).
      "a/" + name100,
      dir154 + "/" + name100,
      dir155 + "/" + name100,
      // The prefix is too long, or the name is: pax.
      dir156 + "/" + name100,
      dir155 + "/" + name101,
      name101,
      // Many components, the split is possible far from the start.
      repeat("component/", 20) + "file",
      repeat("component/", 30) + "file",
      // A long path without any '/' that works as a split.
      std::string(300, 'x'),
      repeat("y/", 600) + "end",
      std::string(5000, 'z'),
      // Not ASCII.
      "caf\xc3\xa9/\xe2\x82\xac" + std::string(120, 'e') + "/name",
      std::string(99, 'x') + "\xc3\xa9",
      // A directory with a long path.
      repeat("longdir/", 40),
  };

  for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
    item.entry = file(paths[i], 3);

    if (paths[i].back() == '/') {
      item.entry.type = archive::TarEntry::DIRECTORY;
      item.entry.size = 0;
      item.hasData = false;
    } else {
      item.hasData = true;
    }

    items.push_back(item);
  }

  // Long link targets, and the hard link to a long path.
  item.hasData = false;
  item.entry = archive::TarEntry();
  item.entry.type = archive::TarEntry::SYMLINK;
  item.entry.mtime = 5;

  for (size_t length : {size_t(99), size_t(100), size_t(101), size_t(300),
                        size_t(5000)}) {
    item.entry.path = "link-" + std::to_string(length);
    item.entry.link = std::string(length, 't');
    items.push_back(item);
  }

  item.entry.path = std::string(200, 'l') + "/symlink";
  item.entry.link = std::string(200, 'm');
  items.push_back(item);
  item.entry.type = archive::TarEntry::HARDLINK;
  item.entry.path = "hardlink-to-a-long-path";
  item.entry.link = paths[11];
  items.push_back(item);

  writeAndVerify("paths", items, false);
}

TEST("tar files of 8 GiB and more use the size of a pax header") {
  harness::requirePython();
  std::vector<Item> items;
  Item item;
  item.hasData = false;
  item.entry = file("just-below-8-GiB", 077777777777ull);
  items.push_back(item);
  item.entry = file("exactly-8-GiB", 077777777777ull + 1);
  items.push_back(item);
  item.entry = file("9-GiB-and-a-bit", 9ull * (1ull << 30) + 12345);
  items.push_back(item);
  item.hasData = true;
  item.entry = file("small-after-the-big-ones", 100);
  items.push_back(item);

  // The files are zeros, which the sink does not store; the tools skip them
  // with a seek.
  writeAndVerify("huge", items, true, false);
}

TEST("the tar writer checks the sizes and the order of its calls") {
  compress::MemorySink sink;
  archive::TarWriter writer(sink);
  std::string error;
  uint8_t byte = 1;

  CHECK(!writer.write(&byte, 1, error));
  CHECK(!writer.end(error));

  archive::TarEntry entry = file("a", 2);
  REQUIRE(writer.begin(entry, error));
  CHECK(!writer.begin(entry, error));
  CHECK(!writer.finish(error));
  REQUIRE(writer.write(&byte, 1, error));
  CHECK(!writer.end(error));
  CHECK_CONTAINS(error, "less data");
  REQUIRE(writer.write(&byte, 1, error));
  CHECK(!writer.write(&byte, 1, error));
  CHECK_CONTAINS(error, "more data");
  REQUIRE(writer.end(error));

  CHECK(!writer.begin(file("", 0), error));
  CHECK(!writer.begin(file("/absolute", 0), error));
  CHECK(!writer.begin(file(std::string("nul\0in", 6), 0), error));

  archive::TarEntry link;
  link.type = archive::TarEntry::SYMLINK;
  link.path = "link";
  CHECK(!writer.begin(link, error));

  REQUIRE(writer.finish(error));
  CHECK(!writer.begin(entry, error));
  CHECK(!writer.finish(error));
}

namespace {

class RefusingSink : public compress::Sink {
public:
  RefusingSink() : limit(0) {}

  bool write(const uint8_t *, size_t size) override {
    if (size > limit)
      return false;

    limit -= size;
    return true;
  }

  size_t limit;
};

} // unnamed namespace

TEST("the tar writer stays failed after the sink failed") {
  RefusingSink sink;
  sink.limit = 512;
  archive::TarWriter writer(sink);
  std::string error;
  REQUIRE(writer.begin(file("a", 600), error));
  uint8_t data[600] = {0};
  CHECK(!writer.write(data, sizeof(data), error));
  CHECK_CONTAINS(error, "cannot write");
  CHECK(!writer.write(data, 1, error));
  CHECK(!writer.end(error));
  CHECK(!writer.begin(file("b", 0), error));
}

TEST("the tar writer counts the entries") {
  compress::MemorySink sink;
  archive::TarWriter writer(sink);
  std::string error;
  CHECK_EQ(writer.entryCount(), static_cast<uint64_t>(0));
  REQUIRE(writer.begin(file("a", 0), error));
  REQUIRE(writer.end(error));
  archive::TarEntry dir = file("d", 0);
  dir.type = archive::TarEntry::DIRECTORY;
  REQUIRE(writer.begin(dir, error));
  REQUIRE(writer.end(error));
  CHECK_EQ(writer.entryCount(), static_cast<uint64_t>(2));
  REQUIRE(writer.finish(error));
  CHECK_EQ(writer.entryCount(), static_cast<uint64_t>(2));
}
