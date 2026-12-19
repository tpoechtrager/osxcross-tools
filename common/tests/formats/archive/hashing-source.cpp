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

#include "common/formats/archive/hashing-source.h"

#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

Bytes bytes(const std::string &text) { return Bytes(text.begin(), text.end()); }

// Reads all of the source in pieces of 'piece' bytes.
void readAll(const archive::Source &source, size_t piece) {
  Bytes buffer(piece);
  std::string error;

  for (uint64_t pos = 0; pos < source.size();) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(piece, source.size() - pos));
    REQUIRE(source.read(pos, buffer.data(), part, error));
    pos += part;
  }
}

} // unnamed namespace

// The digests are those of the FIPS 180 examples and of the NIST test of a
// million "a".
TEST("a hashing source gives the SHA-1 and SHA-256 of what was read") {
  const Bytes abc = bytes("abc");
  archive::MemorySource source(abc);
  archive::HashingSource sha1(source, crypto::SHA1);
  readAll(sha1, 2);
  std::string digest, error;
  REQUIRE(sha1.finish(digest, error));
  CHECK_EQ(digest, "a9993e364706816aba3e25717850c26c9cd0d89d");

  archive::HashingSource sha256(source, crypto::SHA256);
  readAll(sha256, 3);
  REQUIRE(sha256.finish(digest, error));
  CHECK_EQ(digest,
           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

  const Bytes million(1000000, 'a');
  archive::MemorySource large(million);

  for (size_t piece : {size_t(65536), size_t(1000000), size_t(777)}) {
    ut::Context context("pieces of " + std::to_string(piece));
    archive::HashingSource hashed(large, crypto::SHA1);
    readAll(hashed, piece);
    REQUIRE(hashed.finish(digest, error));
    CHECK_EQ(digest, "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
  }
}

TEST("a hashing source reads what the reader left, and an empty source") {
  const Bytes million(1000000, 'a');
  archive::MemorySource large(million);
  archive::HashingSource hashed(large, crypto::SHA1);
  Bytes buffer(1000);
  std::string error, digest;
  REQUIRE(hashed.read(0, buffer.data(), buffer.size(), error));
  REQUIRE(hashed.read(1000, buffer.data(), buffer.size(), error));
  REQUIRE(hashed.finish(digest, error));
  CHECK_EQ(digest, "34aa973cd4c4daa4f61eeb2bdbad27316534016f");

  const Bytes none;
  archive::MemorySource empty(none);
  archive::HashingSource nothing(empty, crypto::SHA1);
  REQUIRE(nothing.finish(digest, error));
  CHECK_EQ(digest, "da39a3ee5e6b4b0d3255bfef95601890afd80709");
}

TEST("a hashing source refuses reads that are not in order or fail") {
  const Bytes data(5000, 'x');
  archive::MemorySource source(data);
  archive::HashingSource hashed(source, crypto::SHA1);
  Bytes buffer(100);
  std::string error, digest;
  REQUIRE(hashed.read(0, buffer.data(), 100, error));
  // Skipping ahead and reading again are both reads out of order.
  REQUIRE(hashed.read(200, buffer.data(), 100, error));
  CHECK(!hashed.finish(digest, error));
  CHECK_CONTAINS(error, "not read in order");

  archive::HashingSource again(source, crypto::SHA1);
  REQUIRE(again.read(0, buffer.data(), 100, error));
  REQUIRE(again.read(0, buffer.data(), 100, error));
  CHECK(!again.finish(digest, error));

  // A read beyond the end fails and is passed on.
  archive::HashingSource beyond(source, crypto::SHA1);
  CHECK(!beyond.read(4950, buffer.data(), 100, error));
  CHECK_CONTAINS(error, "beyond");
}
