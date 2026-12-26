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

#include "common/codesign/signature/stream-hash.h"

#include <sys/stat.h>

#include <algorithm>

#include "common/codesign/signature/code-directory.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string makeData(size_t size) {
  std::string data(size, '\0');

  for (size_t i = 0; i < size; ++i)
    data[i] = static_cast<char>(i * 7 + i / 251);

  return data;
}

} // unnamed namespace

TEST("hashes of a file that is read in pieces") {
  // SHA-1 and SHA-256 from Python's hashlib, around the size of the pieces.
  struct Case {
    size_t size;
    const char *sha1, *sha256;
  } cases[] = {
      {0, "da39a3ee5e6b4b0d3255bfef95601890afd80709",
       "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      {1048575, "0d0f2f18afd60378744a5ebe1a1ea1eeba06c130",
       "f026d0087f9ff402b3a63fa604c0f5943093fd9b7a0d1044c57dac59785d4e86"},
      {1048576, "32dcd91b409b06fe7f0f0db6d04a9e6756b5b339",
       "07f4465ef6fe98070beaf8d8d01454b5d11f6cd4ff86a139d92cd031b46ddfdc"},
      {1048577, "1531b1c505894fe25f838a1d37216ee9b5af7030",
       "7d129a470ea3dee543fdd2b4423cb950a5037750f9427a1b4b6488a7b7ff574c"},
      {2097152, "2639caa963a7cc379078541453864a4e2e8be9fe",
       "32f2f6348e3793a665a49d4c8b699f8e837926322f60544e64869b039ab171a1"},
      {3145729, "0a4c507adfd392fe9fc1aa995e96862abaa2c5dc",
       "96374ff1b2aa41d5c52d75358b2d5f5b44f299149d48f0da9b07f4fdb91b47f0"},
  };

  const std::string path = ut::tmpDir() + "/data";

  for (const Case &c : cases) {
    ut::Context context(std::to_string(c.size));
    REQUIRE(ut::writeFile(path, makeData(c.size)));
    std::vector<util::Bytes> digests;
    std::string error;
    REQUIRE(signature::hashFile(
        path, {signature::HashTypeSHA1, signature::HashTypeSHA256}, digests,
        error));
    CHECK_EQ(util::toHex(digests[0]), c.sha1);
    CHECK_EQ(util::toHex(digests[1]), c.sha256);
  }
}

TEST("only regular files are hashed") {
  std::vector<util::Bytes> digests;
  std::string error;
  CHECK(!signature::hashFile(ut::tmpDir(), {signature::HashTypeSHA1}, digests,
                             error));
  CHECK(!signature::hashFile(ut::tmpDir() + "/missing",
                             {signature::HashTypeSHA1}, digests, error));
  const std::string fifo = ut::tmpDir() + "/fifo";
  REQUIRE(!mkfifo(fifo.c_str(), 0600));
  CHECK(!signature::hashFile(fifo, {signature::HashTypeSHA1}, digests, error));
}

TEST("page hashes of data that is read in pieces") {
  // Pages that are smaller and larger than the pieces, and one page.
  const std::string data = makeData(2 * signature::HashPieceSize + 12345);
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(data.data());
  const signature::ReadFunction read = [&](uint64_t offset, uint8_t *buffer,
                                           size_t size) {
    std::copy(bytes + offset, bytes + offset + size, buffer);
    return true;
  };
  const uint64_t pageSizes[] = {0, 4096, 1 << 20, 3 << 19, 1 << 22};
  std::vector<signature::PageRequest> requests;

  for (uint64_t pageSize : pageSizes)
    requests.push_back({signature::HashTypeSHA256, pageSize});

  std::vector<std::vector<util::Bytes>> hashes;
  REQUIRE(signature::hashPagesFrom(read, data.size(), requests, hashes));

  for (size_t i = 0; i < requests.size(); ++i) {
    ut::Context context(std::to_string(pageSizes[i]));
    CHECK(hashes[i] == signature::hashPages(bytes, data.size(), pageSizes[i],
                                            signature::HashTypeSHA256));
  }

  REQUIRE(signature::hashPagesFrom(read, 0, requests, hashes));
  CHECK(hashes[0].empty());
  CHECK(!signature::hashPagesFrom(
      [](uint64_t, uint8_t *, size_t) { return false; }, 1, requests, hashes));
}
