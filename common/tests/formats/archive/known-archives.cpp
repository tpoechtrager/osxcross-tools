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

#include "common/formats/archive/known-archives.h"

#include <cstring>
#include <sstream>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

Bytes bytes(const std::string &text) { return Bytes(text.begin(), text.end()); }

// A memory source that counts the bytes that were read from it.
class CountingSource : public archive::MemorySource {
public:
  explicit CountingSource(const Bytes &data)
      : archive::MemorySource(data), bytesRead(0), failing(false) {}

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    if (failing) {
      error = "input/output error";
      return false;
    }

    bytesRead += size;
    return archive::MemorySource::read(offset, buffer, size, error);
  }

  mutable uint64_t bytesRead;
  bool failing;
};

// The digests are from Python's hashlib.
const char *const AbcSha256 =
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
const char *const AbcSha1 = "a9993e364706816aba3e25717850c26c9cd0d89d";
const char *const AbdSha256 =
    "a52d159f262b2c6ddb724a61840befc36eb30c88877a4030b65cbe86298449c9";
const char *const AbdSha1 = "cb4cc28df0fdbe0ecf9d9662e294b118092a5735";
const char *const Zeros =
    "0000000000000000000000000000000000000000000000000000000000000000";
const char *const HelloSha1 = "2aae6c35c94fcfb415dbe95f408b9ce91ee846ed";

archive::KnownArchive entry(uint64_t size, const char *sha256,
                            const char *sha1, const char *version,
                            const char *sources) {
  const archive::KnownArchive result = {size,    sha256, sha1,
                                        "Xcode", version, "9M2199",
                                        sources, "test.dmg"};
  return result;
}

} // unnamed namespace

TEST("a known archive is found by size and SHA-256") {
  const archive::KnownArchive table[] = {
      entry(3, AbcSha256, nullptr, "3.1", "own,xcr")};
  const Bytes data = bytes("abc");
  CountingSource source(data);
  std::string text, error;

  REQUIRE(archive::checkKnownArchive(source, table, 1, true, text, error) ==
          archive::KNOWN_ARCHIVE_MATCH);
  CHECK_EQ(text, "Known archive: ok (Xcode 3.1, 9M2199; SHA-256 matches, "
                 "confirmed by xcodereleases)");
  CHECK_EQ(source.bytesRead, uint64_t(3));

  REQUIRE(archive::checkKnownArchive(source, table, 1, false, text, error) ==
          archive::KNOWN_ARCHIVE_MATCH);
  CHECK_EQ(text, "Known archive (Xcode 3.1, 9M2199; SHA-256 matches, "
                 "confirmed by xcodereleases)");
}

TEST("an entry with only a SHA-1 is checked with the SHA-1") {
  const archive::KnownArchive table[] = {
      entry(3, nullptr, AbcSha1, "4.2", "xcr")};
  const Bytes data = bytes("abc");
  CountingSource source(data);
  std::string text, error;

  REQUIRE(archive::checkKnownArchive(source, table, 1, true, text, error) ==
          archive::KNOWN_ARCHIVE_MATCH);
  CHECK_EQ(text, "Known archive: ok (Xcode 4.2, 9M2199; SHA-1 matches, "
                 "confirmed by xcodereleases)");

  const Bytes other = bytes("abd");
  CountingSource wrong(other);
  CHECK(archive::checkKnownArchive(wrong, table, 1, true, text, error) ==
        archive::KNOWN_ARCHIVE_NO_MATCH);
  CHECK_EQ(wrong.bytesRead, uint64_t(3));
}

TEST("a size that no entry has is not hashed") {
  const archive::KnownArchive table[] = {
      entry(3, AbcSha256, nullptr, "3.1", "own,xcr"),
      entry(11, nullptr, HelloSha1, "3.2", "xcr")};
  const Bytes data = bytes("abcd");
  CountingSource source(data);
  std::string text, error;

  CHECK(archive::checkKnownArchive(source, table, 2, true, text, error) ==
        archive::KNOWN_ARCHIVE_NO_MATCH);
  CHECK_EQ(source.bytesRead, uint64_t(0));

  // Sizes below the first and above the last entry, and an empty table.
  const Bytes empty;
  CountingSource none(empty);
  CHECK(archive::checkKnownArchive(none, table, 2, true, text, error) ==
        archive::KNOWN_ARCHIVE_NO_MATCH);
  const Bytes large(12, 'x');
  CountingSource big(large);
  CHECK(archive::checkKnownArchive(big, table, 2, true, text, error) ==
        archive::KNOWN_ARCHIVE_NO_MATCH);
  CHECK(archive::checkKnownArchive(source, table, 0, true, text, error) ==
        archive::KNOWN_ARCHIVE_NO_MATCH);
  CHECK_EQ(source.bytesRead + none.bytesRead + big.bytesRead, uint64_t(0));
}

TEST("a file of a known size with another hash is not a known archive") {
  const archive::KnownArchive table[] = {
      entry(3, AbcSha256, nullptr, "3.1", "own,xcr")};
  const Bytes data = bytes("abd");
  CountingSource source(data);
  std::string text, error;

  CHECK(archive::checkKnownArchive(source, table, 1, true, text, error) ==
        archive::KNOWN_ARCHIVE_NO_MATCH);
  CHECK_EQ(source.bytesRead, uint64_t(3));
  CHECK(text.empty());
}

TEST("an entry with both hashes uses only the SHA-256") {
  // The SHA-1 is right and the SHA-256 is that of another file: the SHA-1 must
  // not be consulted.
  const archive::KnownArchive table[] = {
      entry(3, AbdSha256, AbcSha1, "3.1", "own,xcr")};
  const Bytes data = bytes("abc");
  CountingSource source(data);
  std::string text, error;

  CHECK(archive::checkKnownArchive(source, table, 1, true, text, error) ==
        archive::KNOWN_ARCHIVE_NO_MATCH);
  CHECK_EQ(source.bytesRead, uint64_t(3));
}

TEST("entries of the same size are all tried with one pass over the file") {
  const archive::KnownArchive table[] = {
      entry(2, AbcSha256, nullptr, "1.0", "own"),
      entry(3, AbcSha256, nullptr, "3.1", "own"),
      entry(3, AbdSha256, nullptr, "3.2", "own,xcr"),
      entry(3, Zeros, nullptr, "3.3", "own"),
      entry(4, AbcSha256, nullptr, "4.0", "own")};
  const Bytes data = bytes("abd");
  CountingSource source(data);
  std::string text, error;

  REQUIRE(archive::checkKnownArchive(source, table, 5, true, text, error) ==
          archive::KNOWN_ARCHIVE_MATCH);
  CHECK_EQ(text, "Known archive: ok (Xcode 3.2, 9M2199; SHA-256 matches, "
                 "confirmed by xcodereleases)");
  CHECK_EQ(source.bytesRead, uint64_t(3));

  // The first entry of the size is found too, and one that has only the own
  // checksums is named so.
  const Bytes first = bytes("abc");
  CountingSource again(first);
  REQUIRE(archive::checkKnownArchive(again, table, 5, true, text, error) ==
          archive::KNOWN_ARCHIVE_MATCH);
  CHECK_EQ(text, "Known archive: ok (Xcode 3.1, 9M2199; SHA-256 matches, "
                 "confirmed by own checksums)");

  // The last entry of the size has no match, with one pass over the file.
  const Bytes none = bytes("xyz");
  CountingSource nothing(none);
  CHECK(archive::checkKnownArchive(nothing, table, 5, true, text, error) ==
        archive::KNOWN_ARCHIVE_NO_MATCH);
  CHECK_EQ(nothing.bytesRead, uint64_t(3));
}

TEST("a read error is reported and no archive is known") {
  const archive::KnownArchive table[] = {
      entry(3, AbcSha256, nullptr, "3.1", "own,xcr")};
  const Bytes data = bytes("abc");
  CountingSource source(data);
  source.failing = true;
  std::string text, error;

  CHECK(archive::checkKnownArchive(source, table, 1, true, text, error) ==
        archive::KNOWN_ARCHIVE_FAILED);
  CHECK_EQ(error, "input/output error");
}

TEST("an entry without a build gives a description without it") {
  archive::KnownArchive table[] = {entry(3, nullptr, AbdSha1, "2.0", "xcr")};
  table[0].build = "";
  const Bytes data = bytes("abd");
  CountingSource source(data);
  std::string text, error;

  REQUIRE(archive::checkKnownArchive(source, table, 1, true, text, error) ==
          archive::KNOWN_ARCHIVE_MATCH);
  CHECK_EQ(text, "Known archive: ok (Xcode 2.0; SHA-1 matches, confirmed by "
                 "xcodereleases)");
}

TEST("a table for tests replaces the built-in one until it is reset") {
  const archive::KnownArchive table[] = {
      entry(3, AbcSha256, nullptr, "7.7", "own,xcr")};
  const Bytes data = bytes("abc");
  archive::MemorySource source(data);
  std::string text, error;

  archive::setKnownArchivesForTesting(table, 1);
  size_t count;
  CHECK(archive::getKnownArchives(count) == table);
  CHECK_EQ(count, size_t(1));
  CHECK(archive::checkKnownArchive(source, true, text, error) ==
        archive::KNOWN_ARCHIVE_MATCH);
  CHECK_CONTAINS(text, "Xcode 7.7");

  archive::setKnownArchivesForTesting(nullptr, 0);
  CHECK(archive::getKnownArchives(count) != table);
  CHECK(archive::checkKnownArchive(source, true, text, error) ==
        archive::KNOWN_ARCHIVE_NO_MATCH);
}

namespace {

// A MacBinary III header for a file name "A" with a data fork of 3 bytes and a
// resource fork of 5 bytes; the CRC-16 is from Python's binascii.crc_hqx.
Bytes macBinary(const std::string &fork) {
  Bytes file(128, 0);
  file[1] = 1;
  file[2] = 'A';
  file[86] = 3;
  file[90] = 5;
  memcpy(&file[102], "mBIN", 4);
  file[122] = 130;
  file[123] = 129;
  file[124] = 0xaf;
  file[125] = 0xf4;
  file.insert(file.end(), fork.begin(), fork.end());
  file.resize(256, 0);
  file.insert(file.end(), 5, 'X');
  return file;
}

} // unnamed namespace

TEST("a MacBinary file is looked up by its data fork, not as a whole") {
  const Bytes file = macBinary("abc");
  CountingSource source(file);
  std::string text, error;
  const archive::KnownArchive fork[] = {
      entry(3, AbcSha256, nullptr, "1.5", "xcr")};

  REQUIRE(archive::checkKnownDiskImage(source, fork, 1, true, text, error) ==
          archive::KNOWN_ARCHIVE_MATCH);
  CHECK_EQ(text, "Known archive: ok (Xcode 1.5, 9M2199; SHA-256 matches, "
                 "confirmed by xcodereleases; data fork of a MacBinary file)");
  // Only the fork was read, after the header.
  CHECK_EQ(source.bytesRead, uint64_t(128 + 3));

  // The hash of the whole file, with its header and the resource fork, is not
  // a match.
  const std::string whole = util::toHex(crypto::hash(crypto::SHA256, file));
  const archive::KnownArchive all[] = {
      entry(file.size(), whole.c_str(), nullptr, "1.5", "xcr")};
  CHECK(archive::checkKnownDiskImage(source, all, 1, true, text, error) ==
        archive::KNOWN_ARCHIVE_NO_MATCH);

  // A file that is not MacBinary is looked up as it is.
  const Bytes plain = bytes("abc");
  CountingSource other(plain);
  REQUIRE(archive::checkKnownDiskImage(other, fork, 1, false, text, error) ==
          archive::KNOWN_ARCHIVE_MATCH);
  CHECK_EQ(text, "Known archive (Xcode 1.5, 9M2199; SHA-256 matches, "
                 "confirmed by xcodereleases)");
}

namespace {

std::vector<std::string> splitTabs(const std::string &line) {
  std::vector<std::string> fields;
  std::istringstream stream(line);
  std::string field;

  while (std::getline(stream, field, '\t'))
    fields.push_back(field);

  // A last empty field is lost by getline().
  if (!line.empty() && line[line.size() - 1] == '\t')
    fields.push_back("");

  return fields;
}

} // unnamed namespace

// The table is compared with the manifest, not with a copy of it.
TEST("the built-in table is the manifest, sorted by size") {
  std::string text;
  REQUIRE(ut::readFile(std::string(UT_COMMON_DIR) +
                           "/formats/known-archives/manifest.tsv",
                       text));
  std::vector<std::vector<std::string>> lines;
  std::istringstream stream(text);
  std::string line;

  while (std::getline(stream, line)) {
    if (!line.empty() && line[0] != '#')
      lines.push_back(splitTabs(line));
  }

  size_t count;
  const archive::KnownArchive *table = archive::getKnownArchives(count);
  REQUIRE(count == lines.size());

  for (size_t i = 0; i < count; ++i) {
    ut::Context context("entry " + std::to_string(i));
    REQUIRE(lines[i].size() == 8);
    CHECK(i == 0 || table[i - 1].size <= table[i].size);
    CHECK_EQ(std::to_string(table[i].size), lines[i][0]);
    CHECK_EQ(table[i].sha256 ? table[i].sha256 : "-", lines[i][1]);
    CHECK_EQ(table[i].sha1 ? table[i].sha1 : "-", lines[i][2]);
    CHECK_EQ(std::string(table[i].product), lines[i][3]);
    CHECK_EQ(std::string(table[i].version), lines[i][4]);
    CHECK_EQ(std::string(table[i].build), lines[i][5]);
    CHECK_EQ(std::string(table[i].sources), lines[i][6]);
    CHECK_EQ(std::string(table[i].fileName), lines[i][7]);
    CHECK(table[i].sha256 || table[i].sha1);
  }
}
