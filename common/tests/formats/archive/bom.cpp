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

#include "common/formats/archive/bom.h"

#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/tests/harness/bom-reader.h"
#include "test-framework/test.h"

namespace {

const uint32_t Time = 1700000000;

archive::BomEntry entry(size_t parent, const std::string &name,
                        archive::BomType type, uint32_t mode, uint64_t size,
                        uint32_t checksum) {
  archive::BomEntry result;
  result.parent = parent;
  result.name = name;
  result.type = type;
  result.mode = mode;
  result.uid = 501;
  result.gid = 20;
  result.mtime = Time;
  result.size = size;
  result.checksum = checksum;
  return result;
}

archive::BomEntry directory(size_t parent, const std::string &name,
                            size_t entries) {
  return entry(parent, name, archive::BOM_DIRECTORY, 040755,
               archive::bomDirectorySize(entries), 0);
}

archive::BomEntry file(size_t parent, const std::string &name, uint64_t size,
                       uint32_t checksum) {
  return entry(parent, name, archive::BOM_FILE, 0100644, size, checksum);
}

std::vector<archive::BomEntry> root(size_t entries) {
  return std::vector<archive::BomEntry>(1,
                                        directory(archive::NoBomEntry, ".",
                                                  entries));
}

harness::BomContents writeAndRead(
    const std::vector<archive::BomEntry> &entries,
    const std::vector<archive::BomTotal> &totals) {
  std::vector<uint8_t> bytes;
  std::string error;
  REQUIRE(archive::writeBom(entries, totals, bytes, error));
  harness::BomContents contents;
  REQUIRE(harness::readBom(bytes, contents, error));
  return contents;
}

harness::BomContents writeAndRead(
    const std::vector<archive::BomEntry> &entries) {
  return writeAndRead(entries, archive::sumBomTotals(entries));
}

std::string hex(const harness::BomPath &path) {
  return util::toHex(path.record);
}

} // unnamed namespace

// The records and listings are those of mkbom and lsbom of macOS 27 for the
// same folders.
TEST("a Bom has the records of mkbom, also for hard links") {
  std::vector<archive::BomEntry> entries = root(4);
  entries.push_back(directory(0, "d", 2));
  entries.push_back(file(0, "c", 18, 3339376660u));
  entries.push_back(file(0, "a", 6, 3015617425u));
  entries.push_back(file(0, "b", 6, 3015617425u));
  entries.back().linkOf = 3;
  entries.push_back(file(1, "c3", 18, 3339376660u));
  entries.back().linkOf = 2;
  entries.push_back(file(1, "c2", 18, 3339376660u));
  entries.back().linkOf = 2;

  const harness::BomContents bom = writeAndRead(entries);
  CHECK_EQ(harness::listBom(bom),
           std::string(".\t40755\t501/20\n"
                       "./a\t100644\t501/20\t6\t3015617425\n"
                       "./b\t100644\t501/20\t6\t3015617425\n"
                       "./c\t100644\t501/20\t18\t3339376660\n"
                       "./d\t40755\t501/20\n"
                       "./d/c2\t100644\t501/20\t18\t3339376660\n"
                       "./d/c3\t100644\t501/20\t18\t3339376660\n"));
  REQUIRE(bom.paths.size() == size_t(7));
  CHECK_EQ(hex(bom.paths[0]),
           std::string("0201000f41ed000001f5000000146553f100000000c001"
                       "0000000000000000"));
  CHECK_EQ(hex(bom.paths[1]),
           std::string("0101000f81a4000001f5000000146553f1000000000601"
                       "b3beab910000000000000000"));
  CHECK_EQ(bom.paths[1].recordBlock, bom.paths[2].recordBlock);
  CHECK_EQ(bom.paths[3].recordBlock, bom.paths[6].recordBlock);
  CHECK_EQ(bom.pathCount, 8u);
  REQUIRE(bom.totals.size() == size_t(1));
  CHECK_EQ(bom.totals[0].second, 24u);
  REQUIRE(bom.links.size() == size_t(2));
  CHECK(bom.links.at(bom.paths[1].recordBlock) ==
        std::vector<std::string>({"./a", "./b"}));
  CHECK(bom.links.at(bom.paths[3].recordBlock) ==
        std::vector<std::string>({"./c", "./d/c2", "./d/c3"}));
  CHECK(bom.variables == std::vector<std::string>(
                             {"BomInfo", "Paths", "HLIndex", "VIndex",
                              "Size64"}));
}

TEST("a Bom has the records of links, programs and entries without checksum") {
  std::vector<archive::BomEntry> entries = root(4);
  entries.push_back(
      entry(0, "l", archive::BOM_SYMLINK, 0120755, 1, 0x48c279feu));
  entries.back().target = "a";

  entries.push_back(entry(0, "thin-arm64", archive::BOM_FILE, 0100755, 16840,
                          0x0a488765u));
  entries.back().mtime = 0x6553e2f0;
  const archive::BomArch arm64 = {0x100000c, 0, 16840, 0x0a488765u};
  entries.back().archs.push_back(arm64);

  entries.push_back(entry(0, "fat", archive::BOM_FILE, 0100755, 33216,
                          0x589ac745u));
  entries.back().mtime = 0x6553e2f0;
  const archive::BomArch slices[] = {{0x1000007, 3, 4272, 0xba4b2200u},
                                     {0x100000c, 0, 16832, 0xe082ad62u}};
  entries.back().archs.assign(slices, slices + 2);
  entries.back().universal = true;

  entries.push_back(entry(0, "._a", archive::BOM_FILE, 0100644, 0, 0));
  entries.back().uid = entries.back().gid = entries.back().mtime = 0;
  entries.back().summed = false;

  const harness::BomContents bom = writeAndRead(entries);
  REQUIRE(bom.paths.size() == size_t(5));
  CHECK_EQ(bom.paths[1].path, std::string("./._a"));
  CHECK_EQ(hex(bom.paths[1]),
           std::string("0101000181a40000000000000000000000000000000001"
                       "0000000000000000"));
  CHECK_EQ(hex(bom.paths[2]),
           std::string("0101200f81ed000001f5000000146553e2f0000081c001589ac745"
                       "01000000020100000700000003000010b0ba4b2200"
                       "0100000c00000000000041c0e082ad62"
                       "0000000000000000"));
  CHECK_EQ(hex(bom.paths[3]),
           std::string("0301000fa1ed000001f5000000146553f100000000010148c279fe"
                       "0000000261000000000000000000"));
  CHECK_EQ(hex(bom.paths[4]),
           std::string("0101100f81ed000001f5000000146553e2f0000041c8010a488765"
                       "01000000010100000c00000000000041c80a488765"
                       "0000000000000000"));
  // The link without slices, then the processor types as they appear.
  const std::vector<std::pair<uint32_t, uint32_t>> totals = {
      {0, 1}, {0x100000c, 16840 + 16832}, {0x1000007, 4272}};
  CHECK(bom.totals == totals);
}

TEST("a Bom without files has no totals") {
  const harness::BomContents bom = writeAndRead(root(0));
  CHECK(bom.totals.empty());
  CHECK_EQ(bom.pathCount, 2u);
  CHECK_EQ(harness::listBom(bom), std::string(".\t40755\t501/20\n"));
}

TEST("a Bom with many paths has trees of several levels") {
  const struct {
    size_t files;
    unsigned depth;
  } cases[] = {{0, 1}, {509, 1}, {510, 2}, {20000, 2}, {300000, 3}};
  for (const auto &test : cases) {
    std::vector<archive::BomEntry> entries = root(test.files);
    for (size_t i = 0; i < test.files; ++i)
      entries.push_back(file(0, "f" + std::to_string(1000000 + i), i, 1));
    const harness::BomContents bom = writeAndRead(entries);
    REQUIRE(bom.paths.size() == test.files + 1);
    CHECK_EQ(bom.pathTreeDepth, test.depth);
    if (test.files) {
      CHECK_EQ(bom.paths.back().path,
               "./f" + std::to_string(1000000 + test.files - 1));
      CHECK_EQ(bom.paths.back().size, uint64_t(test.files - 1));
    }
  }
}

TEST("a Bom lists all names of a hard link, also many") {
  for (size_t count : {2, 6, 7, 2000}) {
    std::vector<archive::BomEntry> entries = root(count);
    for (size_t i = 0; i < count; ++i) {
      entries.push_back(file(0, "f" + std::to_string(10000 + i), 6, 1));
      if (i)
        entries.back().linkOf = 1;
    }
    const harness::BomContents bom = writeAndRead(entries);
    REQUIRE(bom.links.size() == size_t(1));
    REQUIRE(bom.links.begin()->second.size() == count);
    CHECK_EQ(bom.links.begin()->second.back(),
             "./f" + std::to_string(10000 + count - 1));
  }
}

TEST("a Bom keeps sizes from 4 GiB in Size64") {
  const uint64_t sizes[] = {2147483647u, 2147483648u, 4294967295u,
                            4294967296u, 1099511627776u};
  std::vector<archive::BomEntry> entries = root(5);
  for (size_t i = 0; i < 5; ++i)
    entries.push_back(file(0, std::to_string(i), sizes[i], 1));
  const harness::BomContents bom = writeAndRead(entries);
  REQUIRE(bom.paths.size() == size_t(6));
  for (size_t i = 0; i < 5; ++i)
    CHECK_EQ(bom.paths[i + 1].size, sizes[i]);
  // The totals are cut to 32 bits.
  REQUIRE(bom.totals.size() == size_t(1));
  CHECK_EQ(bom.totals[0].second,
           uint32_t(2147483647u + 2147483648u + 4294967295u));
}

TEST("a Bom orders names by their bytes and keeps them as they are") {
  std::vector<archive::BomEntry> entries = root(5);
  const char *names[] = {"\xff", "a", "B", "new\nline", "a.b"};
  for (const char *name : names)
    entries.push_back(file(0, name, 1, 1));
  const harness::BomContents bom = writeAndRead(entries);
  std::vector<std::string> paths;
  for (const harness::BomPath &path : bom.paths)
    paths.push_back(path.path);
  CHECK(paths == std::vector<std::string>({".", "./B", "./a", "./a.b",
                                           "./new\nline", "./\xff"}));
}

TEST("the Bom writer refuses entries that are no tree") {
  std::vector<uint8_t> bytes;
  std::string error;
  CHECK(!archive::writeBom(std::vector<archive::BomEntry>(), {}, bytes, error));

  std::vector<archive::BomEntry> entries = root(2);
  entries.push_back(file(0, "a", 1, 1));
  entries.push_back(file(0, "a", 1, 1));
  CHECK(!archive::writeBom(entries, {}, bytes, error));
  CHECK_EQ(error, std::string("a Bom cannot have two entries of the name a"));

  entries.back().name = "b/c";
  CHECK(!archive::writeBom(entries, {}, bytes, error));
  entries.back() = file(1, "b", 1, 1);
  CHECK(!archive::writeBom(entries, {}, bytes, error));
  CHECK_EQ(error, std::string("invalid entry of a Bom: b"));
}

// The digests (SHA-256) are those of the writer as it was before it used
// bom-store.h. The other tests compare its records with mkbom. Another digest
// means that the bytes of installer packages change.
TEST("a Bom keeps its bytes") {
  const struct {
    size_t files;
    size_t links;
    const char *digest;
  } cases[] = {{0, 0,
                "4fedb99f3eb99caee676d9ac918ea7c9"
                "91c4a55884eea0548f55283a6cada34e"},
               {1, 0,
                "24a25a8f8fe5ded5b77d6f891eda5087"
                "7f43a4e24211d82a0968c94c7ed19ab9"},
               {509, 7,
                "23a7193bf429c2bcc1fa2307c5c3c386"
                "4d6277698f15b0559f85ceae3f2282b0"},
               {510, 8,
                "532105006d63535460d71f30e60298b0"
                "2df634997dbfe8bbf4377949d68f1b37"},
               {511, 6,
                "8e04d078ffb5d58c6646c057bd172c17"
                "3b106ecb44b084879b1a0ac93b6e4261"},
               {1019, 0,
                "ddc53e498230d4e99ad8238f27f2fdd1"
                "b1ce56bd12cbd28924e1aa7f0c88c85a"},
               {1020, 0,
                "077f9ce2c4d0752e1e173c3946d9f1f5"
                "aa7ec62a4cc739074046e53b4aa29371"},
               {3000, 2000,
                "361aa429d45c9dcf7377f4c0c74058ea"
                "d94cf9b267ed67cfd1cf679ce1787c20"},
               {261000, 0,
                "79af2e6bc0a653da664e2ad6d077c278"
                "ba03b57e1ee70799c8901f5649d1c773"}};
  for (const auto &test : cases) {
    std::vector<archive::BomEntry> entries = root(test.files);
    for (size_t i = 0; i < test.files; ++i) {
      const uint32_t value = static_cast<uint32_t>(i);
      entries.push_back(file(0, "f" + std::to_string(1000000 + i), i, value));
      if (i > 0 && i < test.links)
        entries.back().linkOf = 1;
      else if (i % 300 == 299)
        entries.back().size = (uint64_t(1) << 32) + i;
      else if (i % 7 == 6) {
        entries.back().type = archive::BOM_SYMLINK;
        entries.back().target = "target" + std::to_string(i);
      }
    }
    std::vector<uint8_t> bytes;
    std::string error;
    REQUIRE(archive::writeBom(entries, archive::sumBomTotals(entries), bytes,
                              error));
    CHECK_EQ(util::toHex(crypto::hash(crypto::SHA256, bytes)),
             std::string(test.digest));
  }
}
