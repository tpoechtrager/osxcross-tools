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

#include "common/formats/package/payload.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <map>
#include <set>

#include "common/base/platform/attributes.h"
#include "common/base/util/cksum.h"
#include "common/formats/archive/apple-double.h"
#include "common/formats/archive/cpio.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const time_t Time = 1700000000;

void setTime(const std::string &path, time_t time) {
  struct timespec times[2] = {{time, 0}, {time, 0}};
  REQUIRE(utimensat(AT_FDCWD, path.c_str(), times, AT_SYMLINK_NOFOLLOW) == 0);
}

struct Collector : archive::CpioHandler {
  Action entry(const archive::CpioEntry &entry) override {
    entries.push_back(entry);
    contents.push_back(std::string());
    return READ_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *data,
            size_t size) override {
    contents.back().append(reinterpret_cast<const char *>(data), size);
    return true;
  }

  std::vector<archive::CpioEntry> entries;
  std::vector<std::string> contents;
};

package::Tree collect(const std::string &root) {
  package::Tree tree;
  std::string refusal, error;
  REQUIRE(package::collectTree(root, package::TreeRules(), tree, refusal,
                               error));
  return tree;
}

uint32_t checksum(const std::string &text) {
  util::PosixCksum sum;
  sum.update(reinterpret_cast<const uint8_t *>(text.data()), text.size());
  return sum.finish();
}

void put32(std::string &text, uint32_t value, bool bigEndian) {
  for (int i = 0; i < 4; ++i)
    text += static_cast<char>(value >> (bigEndian ? 24 - 8 * i : 8 * i));
}

// A universal file whose two "programs" are only Mach-O headers and bytes.
std::string makeUniversal(std::string &first, std::string &second) {
  first.clear();
  put32(first, 0xfeedfacf, false);
  put32(first, 0x1000007, false);
  put32(first, 3, false);
  first.resize(5000, 'x');
  second = std::string(300, 'y');
  std::string file;
  put32(file, 0xcafebabe, true);
  put32(file, 2, true);
  const uint32_t archs[2][4] = {
      {0x1000007, 3, 64, 5000}, {0x100000c, 0, 5064, 300}};

  for (const auto &arch : archs) {
    for (uint32_t value : arch)
      put32(file, value, true);

    put32(file, 0, true);
  }

  file.resize(64, '\0');
  return file + first + second;
}

} // unnamed namespace

TEST("a payload has the entries and the Bom the values of pkgbuild") {
  const std::string root = ut::tmpDir() + "/payload";
  ut::removeAll(root);
  std::string first, second;
  const std::string universal = makeUniversal(first, second);
  REQUIRE(ut::makeDirs(root + "/d"));
  REQUIRE(ut::writeFile(root + "/a", "hello\n"));
  REQUIRE(link((root + "/a").c_str(), (root + "/d/b").c_str()) == 0);
  REQUIRE(ut::writeFile(root + "/fat", universal));
  REQUIRE(ut::writeFile(root + "/thin", first));
  REQUIRE(ut::makeSymlink("a", root + "/l"));

  for (const char *name : {"/a", "/fat", "/thin", "/l"})
    setTime(root + name, Time);

  setTime(root + "/d", Time + 100);
  setTime(root, Time + 200);
  REQUIRE(chmod(root.c_str(), 0755) == 0);
  REQUIRE(chmod((root + "/d").c_str(), 0700) == 0);
  REQUIRE(chmod((root + "/a").c_str(), 0644) == 0);

  const package::Tree tree = collect(root);
  compress::MemorySink sink;
  package::PayloadContents contents;
  std::string error;
  REQUIRE(package::writePayload(tree, package::PayloadSettings(), sink,
                                contents, error));

  Collector cpio;
  archive::CpioReader reader(cpio);
  REQUIRE(reader.feed(sink.bytes.data(), sink.bytes.size(), error));
  const char *const names[] = {".",     "./a",  "./d",  "./d/b",
                               "./fat", "./l",  "./thin"};
  REQUIRE(cpio.entries.size() == 7);

  for (size_t i = 0; i < 7; ++i) {
    CHECK_EQ(cpio.entries[i].name, names[i]);
    CHECK_EQ(cpio.entries[i].uid, 0u);
    CHECK_EQ(cpio.entries[i].gid, 0u);
  }

  CHECK_EQ(cpio.entries[0].mode, 040755u);
  CHECK_EQ(cpio.entries[0].nlink, 7u);
  CHECK_EQ(cpio.entries[2].mode, 040700u);
  CHECK_EQ(cpio.entries[2].mtime, uint64_t(Time + 100));
  CHECK_EQ(cpio.entries[1].ino, cpio.entries[3].ino);
  CHECK_EQ(cpio.entries[1].nlink, 2u);
  CHECK_EQ(cpio.contents[3], "hello\n");
  CHECK_EQ(cpio.entries[5].mode, 0120755u);
  CHECK_EQ(cpio.contents[5], "a");
  // 1 to 512 zeros behind the trailer.
  CHECK_EQ(sink.bytes.size() % 512, size_t(0));

  const std::vector<archive::BomEntry> &bom = contents.bom;
  REQUIRE(bom.size() == 7);
  CHECK_EQ(bom[0].size, 32u * 7);
  CHECK_EQ(bom[2].size, 32u * 3);
  CHECK_EQ(bom[1].checksum, 3015617425u);
  CHECK_EQ(bom[3].linkOf, size_t(1));
  CHECK_EQ(bom[3].parent, size_t(2));
  CHECK_EQ(bom[5].checksum, checksum("a"));
  CHECK_EQ(bom[5].size, 1u);

  CHECK(bom[4].universal);
  CHECK_EQ(bom[4].checksum, checksum(universal));
  REQUIRE(bom[4].archs.size() == 2);
  CHECK_EQ(bom[4].archs[0].cputype, 0x1000007u);
  CHECK_EQ(bom[4].archs[0].size, 5000u);
  CHECK_EQ(bom[4].archs[0].checksum, checksum(first));
  CHECK_EQ(bom[4].archs[1].checksum, checksum(second));
  CHECK(!bom[6].universal);
  REQUIRE(bom[6].archs.size() == 1);
  CHECK_EQ(bom[6].archs[0].cputype, 0x1000007u);
  CHECK_EQ(bom[6].archs[0].cpusubtype, 3u);
  CHECK_EQ(bom[6].archs[0].size, 5000u);
  CHECK_EQ(bom[6].archs[0].checksum, checksum(first));

  // ".", "a" once, "d", "fat", "l" and "thin" in blocks of 512 bytes.
  CHECK_EQ(contents.installKBytes, (1u + 1 + 1 + 11 + 1 + 10) / 2);
  CHECK_EQ(contents.numberOfFiles, 7u);
  REQUIRE(contents.totals.size() == 3);
  // The files without slices and the link, or the largest directory.
  CHECK_EQ(contents.totals[0].size, 32u * 7);
  CHECK_EQ(contents.totals[1].size, 10000u);
  CHECK_EQ(contents.totals[2].size, 300u);
}

TEST("an empty folder still has a first total") {
  const std::string root = ut::tmpDir() + "/payload-empty";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  compress::MemorySink sink;
  package::PayloadContents contents;
  std::string error;
  REQUIRE(package::writePayload(collect(root), package::PayloadSettings(), sink,
                                contents, error));
  REQUIRE(contents.totals.size() == 1);
  CHECK_EQ(contents.totals[0].size, 64u);
  CHECK_EQ(contents.installKBytes, 0u);
  CHECK_EQ(contents.numberOfFiles, 1u);
}

TEST("a payload keeps the owners if asked and cuts later times") {
  const std::string root = ut::tmpDir() + "/payload-owner";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/a", ""));
  setTime(root + "/a", Time);
  setTime(root, Time + 500);
  const package::Tree tree = collect(root);
  const uint32_t user = getuid();
  compress::MemorySink sink;
  package::PayloadContents contents;
  std::string error;

  package::PayloadSettings settings;
  settings.maxTime = Time + 1;
  settings.ownership = package::OWNERSHIP_PRESERVE;
  REQUIRE(package::writePayload(tree, settings, sink, contents, error));
  CHECK_EQ(contents.bom[0].mtime, uint32_t(Time + 1));
  CHECK_EQ(contents.bom[1].mtime, uint32_t(Time));
  CHECK_EQ(contents.bom[1].uid, user);

  settings.ownership = package::OWNERSHIP_PRESERVE_OTHER;
  settings.userId = user;
  REQUIRE(package::writePayload(tree, settings, sink, contents, error));
  CHECK_EQ(contents.bom[1].uid, 0u);
  CHECK_EQ(contents.bom[1].gid, 0u);
  settings.userId = user + 1;
  REQUIRE(package::writePayload(tree, settings, sink, contents, error));
  CHECK_EQ(contents.bom[1].uid, user);
}

TEST("a payload refuses what the formats cannot hold") {
  const std::string root = ut::tmpDir() + "/payload-limits";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/" + std::string(255, 'n'), ""));
  compress::MemorySink sink;
  package::PayloadContents contents;
  std::string error;
  REQUIRE(package::writePayload(collect(root), package::PayloadSettings(), sink,
                                contents, error));

  sink.bytes.clear();

  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/old", ""));
  // Not -1, which the BSDs take as "leave the time as it is".
  setTime(root + "/old", -100);
  CHECK(!package::writePayload(collect(root), package::PayloadSettings(), sink,
                               contents, error));
  CHECK_EQ(error, "'old' has a modification time before 1970 or after 2106");

  // A sparse file of 8 GiB.
  REQUIRE(truncate((root + "/old").c_str(), off_t(8) << 30) == 0);
  setTime(root + "/old", Time);
  CHECK(!package::writePayload(collect(root), package::PayloadSettings(), sink,
                               contents, error));
  CHECK_CONTAINS(error, "--large-payload");
}

TEST("--large-payload splits a large file into entries of one segment") {
  const std::string root = ut::tmpDir() + "/payload-segments";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  const std::string large = "0123456789012345678901234567890123456789x";
  const std::string small(31, 's');
  REQUIRE(ut::writeFile(root + "/large", large));
  REQUIRE(ut::writeFile(root + "/small", small));
  package::PayloadSettings settings;
  settings.largePayload = true;
  settings.segmentSize = 4; // files of 32 bytes or more are split
  compress::MemorySink sink;
  package::PayloadContents contents;
  std::string error;
  REQUIRE(package::writePayload(collect(root), settings, sink, contents,
                                error));
  CHECK_EQ(contents.numberOfFiles, 3u);
  CHECK_EQ(contents.bom[1].size, large.size());
  CHECK_EQ(contents.bom[1].checksum, checksum(large));

  Collector cpio;
  archive::CpioReader reader(cpio);
  REQUIRE(reader.feed(sink.bytes.data(), sink.bytes.size(), error));
  // ".", 11 segments of "large" and "small".
  REQUIRE(cpio.entries.size() == 13);
  std::string joined;
  std::set<uint64_t> inodes;

  for (size_t i = 1; i < 12; ++i) {
    CHECK_EQ(cpio.entries[i].name, "./large");
    CHECK_EQ(cpio.entries[i].size, i < 11 ? 4u : 1u);
    // What the readers ask of the segments that they join again.
    CHECK_EQ(cpio.entries[i].mode, cpio.entries[1].mode);
    CHECK_EQ(cpio.entries[i].mtime, cpio.entries[1].mtime);
    CHECK_EQ(cpio.entries[i].nlink, 1u);
    inodes.insert(cpio.entries[i].ino);
    joined += cpio.contents[i];
  }

  CHECK_EQ(inodes.size(), 11u);
  CHECK_EQ(joined, large);
  CHECK_EQ(cpio.contents[12], small);

  // A large file with several names is not split.
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/a", ""));
  REQUIRE(truncate((root + "/a").c_str(), off_t(8) << 30) == 0);
  REQUIRE(link((root + "/a").c_str(), (root + "/b").c_str()) == 0);
  settings = package::PayloadSettings();
  settings.largePayload = true;
  CHECK(!package::writePayload(collect(root), settings, sink, contents,
                               error));
  CHECK_CONTAINS(error, "with several names");
}

#ifndef __OpenBSD__
TEST("extended attributes become \"._\" entries of a payload") {
  const std::string root = ut::tmpDir() + "/payload-attributes";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root + "/d"));
  REQUIRE(ut::writeFile(root + "/a", "x"));
  REQUIRE(link((root + "/a").c_str(), (root + "/b").c_str()) == 0);
  REQUIRE(ut::writeFile(root + "/d/f", ""));
  const std::vector<uint8_t> value = {'v'};

  if (!platform::writeEntryAttribute(root + "/a", "com.example.a", value))
    return; // a file system without attributes

  REQUIRE(platform::writeEntryAttribute(root + "/d", "com.example.d", value));
  REQUIRE(platform::writeEntryAttribute(root, "com.example.root", value));
  REQUIRE(chmod((root + "/a").c_str(), 0640) == 0);
  REQUIRE(chmod((root + "/d").c_str(), 01777) == 0);
  setTime(root + "/d", Time);
  compress::MemorySink sink;
  package::PayloadContents contents;
  std::string error;
  REQUIRE(package::writePayload(collect(root), package::PayloadSettings(), sink,
                                contents, error));
  Collector cpio;
  archive::CpioReader reader(cpio);
  REQUIRE(reader.feed(sink.bytes.data(), sink.bytes.size(), error));

  const char *const names[] = {".",   "./a",   "./._a", "./b",  "./._b",
                               "./d", "./d/f", "./._d"};
  REQUIRE(cpio.entries.size() == 8);

  for (size_t i = 0; i < 8; ++i)
    CHECK_EQ(cpio.entries[i].name, names[i]);

  // The "._" files of a hard link share its inode, as pkgbuild writes them.
  CHECK_EQ(cpio.entries[2].ino, cpio.entries[1].ino);
  CHECK_EQ(cpio.entries[4].ino, cpio.entries[1].ino);
  CHECK_EQ(cpio.entries[2].mode, 0100640u);
  CHECK_EQ(cpio.entries[2].nlink, 2u);
  CHECK_EQ(cpio.entries[7].mode, 0100666u);
  CHECK_EQ(cpio.entries[7].nlink, 3u);
  CHECK(cpio.entries[7].ino != cpio.entries[5].ino);
  CHECK_EQ(cpio.entries[7].mtime, uint64_t(Time));

  std::vector<platform::Attribute> attributes;
  const std::string &sidecar = cpio.contents[7];
  REQUIRE(archive::parseAppleDouble(
      std::vector<uint8_t>(sidecar.begin(), sidecar.end()), attributes));
  REQUIRE(attributes.size() == 1);
  CHECK_EQ(attributes[0].name, "com.example.d");

  const std::vector<archive::BomEntry> &bom = contents.bom;
  REQUIRE(bom.size() == 8);
  CHECK_EQ(bom[7].name, "._d");
  CHECK_EQ(bom[7].parent, size_t(0));
  CHECK_EQ(bom[7].mode, 041777u);
  CHECK(!bom[7].summed);
  CHECK_EQ(bom[7].mtime, 0u);
  CHECK_EQ(bom[7].size, 0u);
  CHECK_EQ(bom[6].parent, size_t(5));
  CHECK_EQ(bom[3].linkOf, size_t(1));
  CHECK_EQ(contents.numberOfFiles, 8u);
}
#endif

// The bytes of pkgbuild.
TEST("a payload has com.apple.quarantine in the form of AppleDouble files") {
  const std::string root = ut::tmpDir() + "/payload-quarantine";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/a", "x"));
  const std::string value = "0081;3b9aca00;Tool;";

  if (!platform::writeEntryAttribute(
          root + "/a", "com.apple.quarantine",
          std::vector<uint8_t>(value.begin(), value.end())))
    return; // a file system without attributes

  compress::MemorySink sink;
  package::PayloadContents contents;
  std::string error;
  REQUIRE(package::writePayload(collect(root), package::PayloadSettings(), sink,
                                contents, error));
  Collector cpio;
  archive::CpioReader reader(cpio);
  REQUIRE(reader.feed(sink.bytes.data(), sink.bytes.size(), error));
  REQUIRE(cpio.entries.size() == 3);
  CHECK_EQ(cpio.entries[2].name, "./._a");
  const std::string &sidecar = cpio.contents[2];
  std::vector<platform::Attribute> attributes;
  REQUIRE(archive::parseAppleDouble(
      std::vector<uint8_t>(sidecar.begin(), sidecar.end()), attributes));
  REQUIRE(attributes.size() == 1);
  CHECK_EQ(std::string(attributes[0].data.begin(), attributes[0].data.end()),
           "q/" + value + std::string(1, '\0'));
}

TEST("a payload leaves out \"._\" files with a warning") {
  const std::string root = ut::tmpDir() + "/payload-left-out";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root + "/._folder"));
  REQUIRE(ut::writeFile(root + "/._x", ""));
  REQUIRE(mkfifo((root + "/pipe").c_str(), 0600) == 0);
  package::TreeRules rules;
  rules.accept = package::acceptPayloadEntry;
  package::Tree tree;
  std::string refusal, error;
  CHECK(!package::collectTree(root, rules, tree, refusal, error));
  CHECK_EQ(refusal, "'pipe' is a FIFO or device, which a package cannot hold");
  REQUIRE(unlink((root + "/pipe").c_str()) == 0);
  REQUIRE(package::collectTree(root, rules, tree, refusal, error));
  REQUIRE(tree.entries.size() == 2);
  CHECK_EQ(tree.entries[1].name, "._folder");
  REQUIRE(tree.warnings.size() == 1);
  CHECK_CONTAINS(tree.warnings[0], "'._x' is not packed");
}

TEST("the payload of components has the folders between them, not counted") {
  // The case c/diff of the measurements with pkgbuild --component.
  const std::string root = ut::tmpDir() + "/components";
  ut::removeAll(root);
  const std::string a = root + "/one/deep/A.app/Contents";
  const std::string b = root + "/two/B.app/Contents";
  const std::string c = b + "/PlugIns/C.appex/Contents";

  for (const std::string &contents : {a, b, c}) {
    REQUIRE(ut::writeFile(contents + "/MacOS/x", "x"));
    REQUIRE(ut::writeFile(contents + "/Info.plist", std::string(233, ' ')));
  }

  REQUIRE(ut::writeFile(root + "/one/other", "left out"));
  REQUIRE(ut::writeFile(root + "/three/f", "left out"));
  REQUIRE(ut::makeSymlink("one", root + "/link"));
  REQUIRE(chmod(root.c_str(), 0700) == 0);

  package::ComponentLocations locations;
  std::string refusal, error;
  REQUIRE(package::locateComponents(
      {root + "/link/deep/A.app", root + "/two/./B.app/../B.app/"},
      locations, refusal, error));
  REQUIRE(locations.paths.size() == 2);
  REQUIRE(locations.paths[0] == "one/deep/A.app");
  REQUIRE(locations.paths[1] == "two/B.app");

  package::Tree tree;
  REQUIRE(package::collectComponentTree(locations, package::TreeRules(), tree,
                                        refusal, error));
  compress::MemorySink sink;
  package::PayloadContents contents;
  REQUIRE(package::writePayload(tree, package::PayloadSettings(), sink,
                                contents, error));

  Collector cpio;
  archive::CpioReader reader(cpio);
  REQUIRE(reader.feed(sink.bytes.data(), sink.bytes.size(), error));
  REQUIRE(cpio.entries.size() == 20);
  CHECK_EQ(cpio.entries[0].mode, 040700u);
  CHECK_EQ(cpio.entries[1].name, "./one");
  // All entries of the folder on disk count.
  CHECK_EQ(cpio.entries[0].nlink, 6u);
  CHECK_EQ(cpio.entries[1].nlink, 4u);

  REQUIRE(contents.bom.size() == 20);
  CHECK_EQ(contents.bom[0].mode, 0u);
  CHECK_EQ(contents.bom[1].mode, 040755u);
  CHECK_EQ(contents.bom[1].size, 0u);
  CHECK_EQ(contents.bom[1].mtime, 0u);
  REQUIRE(!contents.bom[1].summed);
  CHECK_EQ(contents.numberOfFiles, 16u);
  CHECK_EQ(contents.installKBytes, 1u);
  REQUIRE(contents.totals.size() == 1);
  CHECK_EQ(contents.totals[0].size, 1790u);
}

TEST("a component that is a link or missing is refused") {
  const std::string root = ut::tmpDir() + "/refused";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root + "/A.app"));
  REQUIRE(ut::makeSymlink("A.app", root + "/L.app"));
  package::ComponentLocations locations;
  std::string refusal, error;

  REQUIRE(!package::locateComponents({root + "/L.app"}, locations, refusal,
                                     error));
  REQUIRE(refusal.find("is not a valid bundle component") !=
          std::string::npos);
  REQUIRE(!package::locateComponents({root + "/B.app"}, locations, refusal,
                                     error));
  REQUIRE(refusal.find("does not exist") != std::string::npos);
}
