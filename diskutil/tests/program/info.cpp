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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

// The texts and keys are those of Apple's diskutil on macOS 27.3.1.

#include <unistd.h>

#include "common/base/plist/plist.h"
#include "common/base/udif/trailer.h"
#include "common/formats/image/apfs/object.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A folder "src" to make images of, in the current directory.
struct Setup {
  Setup() : dir(ut::tmpDir() + "/info") {
    ut::removeAll(dir);
    REQUIRE(ut::makeDirs(dir + "/src"));
    REQUIRE(ut::writeFile(dir + "/src/a", "hello"));
    REQUIRE(chdir(dir.c_str()) == 0);
  }

  std::string dir;
};

void make(std::vector<std::string> args) {
  args.insert(args.begin(), {"image", "create"});
  REQUIRE(harness::runTool(args).status == 0);
}

std::string info(std::vector<std::string> args) {
  args.insert(args.begin(), {"image", "info"});
  const harness::Result result = harness::runTool(args);
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  return result.out;
}

std::string failure(const std::string &image) {
  const harness::Result result = harness::runTool({"image", "info", image});
  CHECK_EQ(result.status, 1);
  return result.err;
}

plist::Value facts(const std::string &image) {
  plist::Value value;
  REQUIRE(plist::parse(info({"--plist", "--extra", image}), value));
  return value;
}

// Adds the "uuid" resource that images of Apple's diskutil have.
void addUuid(const std::string &path, const std::string &uuid) {
  std::string image;
  REQUIRE(ut::readFile(path, image));
  REQUIRE(image.size() > udif::TrailerSize);
  std::string koly = image.substr(image.size() - udif::TrailerSize);
  const uint8_t *trailer = reinterpret_cast<const uint8_t *>(koly.data());
  const size_t offset = static_cast<size_t>(udif::getXmlOffset(trailer));
  const size_t length = static_cast<size_t>(udif::getXmlLength(trailer));
  plist::Value root;
  REQUIRE(plist::parse(image.substr(offset, length), root));

  plist::Value item = plist::makeDict();
  item.set("Data", plist::makeData(uuid));
  plist::Value items = plist::makeArray();
  items.append(item);
  plist::Value fork = root["resource-fork"];
  fork.set("uuid", items);
  root.set("resource-fork", fork);

  const std::string xml = plist::writeXML(root);

  for (int i = 0; i < 8; ++i)
    koly[udif::XmlLengthField + i] = static_cast<char>(
        static_cast<uint64_t>(xml.size()) >> (8 * (7 - i)));

  REQUIRE(ut::writeFile(path, image.substr(0, offset) + xml + koly));
}

// Writes 'bytes' as a little endian number into 'text'.
void put(std::string &text, size_t at, uint64_t number, int bytes) {
  for (int i = 0; i < bytes; ++i)
    text[at + i] = static_cast<char>(number >> (8 * i));
}

} // unnamed namespace

TEST("info shows a raw disk without a file system") {
  const Setup setup;
  make({"blank", "--fs", "None", "--size", "1m", "raw"});
  CHECK_EQ(info({"raw.dmg"}), "Image Format: RAW\n"
                              "Format Description: RAW read-write image\n"
                              "\n"
                              "\tSize Info:\n"
                              "\t\tEmpty Bytes: 0\n"
                              "\t\tMin Size Bytes: 512\n"
                              "\t\tSector Count: 1953\n"
                              "\t\tTotal Bytes: 999936\n"
                              "\n"
                              "\tEncryption Info:\n"
                              "\t\tIs Encrypted: 0\n"
                              "\n"
                              "\tPartitions\n"
                              "\t\t0:\n"
                              "\t\t\tcontent-hint: \n"
                              "\t\t\ttotal-space: 999936\n"
                              "\t\t\tused-space: N/A\n"
                              "\t\t\tvolume-name: N/A\n");
}

TEST("info shows the APFS volume of a partitioned disk") {
  const Setup setup;
  make({"blank", "--size", "20m", "blank"});
  const plist::Value value = facts("blank.dmg");
  const plist::Value &partitions = value["Partitions"];
  REQUIRE(partitions.size() == 4);
  CHECK_EQ(partitions[0]["content-hint"].string, "GUID_partition_scheme");
  CHECK_EQ(partitions[1]["content-hint"].string, "Apple_APFS");
  CHECK_EQ(partitions[2]["content-hint"].string, "Apple_APFS_Container");
  CHECK_EQ(partitions[3]["content-hint"].string, "Apple_APFS_Volume");
  CHECK_EQ(partitions[3]["volume-name"].string, "untitled");
  CHECK_EQ(partitions[3]["used-space"].string, "20480");
  CHECK_EQ(partitions[3]["total-space"].string, "19959808");
  CHECK(value["Identity Info"].type == plist::Value::NONE);
  CHECK(value["Runs"].type == plist::Value::NONE);
}

TEST("info shows the checksum, the sizes and the runs of a UDIF image") {
  const Setup setup;
  make({"from", "src", "v", "--format", "UDRO"});
  const plist::Value value = facts("v.dmg");
  CHECK_EQ(value["Image Format"].string, "UDRO");
  CHECK_EQ(value["Compression Info"]["Compression Type"].string, "raw");
  CHECK_EQ(value["Compression Info"]["Compression Ratio"].string, "1");
  CHECK_EQ(value["Identity Info"]["UUID"].string,
           "00000000-0000-0000-0000-000000000000");

  std::string image;
  REQUIRE(ut::readFile("v.dmg", image));
  const std::string sum = image.substr(
      image.size() - udif::TrailerSize + udif::MasterChecksumField + 8, 4);
  char text[16];
  snprintf(text, sizeof(text), "%02x %02x %02x %02x",
           static_cast<uint8_t>(sum[3]), static_cast<uint8_t>(sum[2]),
           static_cast<uint8_t>(sum[1]), static_cast<uint8_t>(sum[0]));
  CHECK_EQ(value["Master Checksum Info"]["Checksum Value"].string, text);

  // Each table of blocks ends with an entry of its own.
  const plist::Value &runs = value["Runs"];
  REQUIRE(runs.size() > 2);
  CHECK_EQ(runs[static_cast<int>(runs.size() - 1)]["Type"].string,
           "terminator");
  CHECK_CONTAINS(info({"--extra", "v.dmg"}), "\tRuns\n\t\t0:\n"
                                             "\t\t\tCompressed Length: ");
}

TEST("info shows the UUID of an image that has one") {
  const Setup setup;
  make({"from", "src", "v", "--format", "UDZO"});
  addUuid("v.dmg", std::string("\x01\x23\x45\x67\x89\xab\xcd\xef"
                               "\x01\x23\x45\x67\x89\xab\xcd\xef",
                               16));
  CHECK_CONTAINS(info({"v.dmg"}),
                 "\t\tUUID: 01234567-89AB-CDEF-0123-456789ABCDEF\n");

  // It is nothing that a conversion warns about.
  const harness::Result result = harness::runTool(
      {"image", "create", "from", "--format", "UDRO", "v.dmg", "w"});
  CHECK_EQ(result.status, 0);
  CHECK(result.err.find("Warning") == std::string::npos);
}

TEST("info fails as Apple's tool does") {
  const Setup setup;
  REQUIRE(ut::writeFile("empty", ""));
  REQUIRE(ut::writeFile("odd", std::string(513, 'x')));
  const std::string prefix = "Error: Failed to retrieve info for disk image: ";
  CHECK_EQ(failure("src"),
           prefix + "The disk image format is not supported by this OS\n");
  CHECK_EQ(failure("empty"), prefix + "The disk image is corrupted\n");
  CHECK_EQ(failure("odd"), prefix + "The disk image is corrupted\n");
  CHECK_CONTAINS(failure("missing"), "Error: Disk Image /");
  CHECK_CONTAINS(failure("missing"), "/info/missing doesn't exist\n");
}

TEST("info escapes what the names of an image hold") {
  const Setup setup;
  make({"from", "src", "v", "--format", "UDZO", "--volumeName",
        "a\x1b\x01\t\n\x7f\xc2\x85\\b"});
  CHECK_CONTAINS(info({"v.dmg"}), "volume-name: a\\x1b\\x01\\x09\\x0a\\x7f"
                                  "\\xc2\\x85\\b\n");
  const std::string name =
      facts("v.dmg")["Partitions"][3]["volume-name"].string;
  CHECK_EQ(name, "a\xef\xbf\xbd\xef\xbf\xbd\t\n\x7f\xc2\x85\\b");

  // The type of an Apple partition map is any 32 bytes.
  std::string disk(8192, 0);
  disk.replace(0, 4, std::string("ER\x02\x00", 4));
  disk.replace(512, 2, "PM");
  disk[512 + 7] = 1;
  disk[512 + 11] = 1;
  disk[512 + 15] = 1;
  disk.replace(512 + 48, 4, "x\n\xff<");
  REQUIRE(ut::writeFile("apm", disk));
  CHECK_CONTAINS(info({"apm"}), "content-hint: x\\x0a\\xff<\n");
  CHECK_EQ(facts("apm")["Partitions"][1]["content-hint"].string,
           "x\n\xef\xbf\xbd<");
}

TEST("info refuses block tables that do not fit the trailer") {
  const Setup setup;
  make({"from", "src", "v", "--format", "UDRO"});
  std::string image;
  REQUIRE(ut::readFile("v.dmg", image));
  image[image.size() - udif::TrailerSize + udif::SectorCountField + 7] ^= 1;
  REQUIRE(ut::writeFile("v.dmg", image));
  CHECK_CONTAINS(failure("v.dmg"), "The disk image is corrupted (the number "
                                   "of sectors does not match");
}

TEST("info leaves out used space that the container cannot hold") {
  const Setup setup;
  make({"blank", "--size", "20m", "b"});
  std::string disk;
  REQUIRE(ut::readFile("b.dmg", disk));
  int changed = 0;

  for (size_t at = 0; at + 4096 <= disk.size(); at += 512) {
    if (disk.compare(at + 32, 4, "APSB") != 0)
      continue;

    put(disk, at + 88, uint64_t(1) << 52, 8);
    put(disk, at,
        image::apfs::computeChecksum(
            reinterpret_cast<const uint8_t *>(disk.data()) + at, 4096),
        8);
    ++changed;
  }

  REQUIRE(changed > 0);
  REQUIRE(ut::writeFile("b.dmg", disk));
  const plist::Value volume = facts("b.dmg")["Partitions"][3];
  CHECK_EQ(volume["volume-name"].string, "untitled");
  CHECK(volume["used-space"].type == plist::Value::NONE);
}
