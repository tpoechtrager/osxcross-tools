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

#include "common/crypto/builtin/sha.h"

#include <algorithm>
#include <sstream>

#include "common/util/bytes.h"
#include "common/tests/harness/python.h"
#include "test-framework/test.h"

namespace {

util::Bytes pattern(size_t size) {
  util::Bytes data(size);

  for (size_t i = 0; i < size; i++)
    data[i] = static_cast<uint8_t>((i * 31 + size + (i >> 9)) & 255);

  return data;
}

template <typename Hash>
std::string digest(const util::Bytes &data, size_t piece) {
  Hash hash;
  uint8_t out[Hash::DigestSize];

  for (size_t pos = 0; pos < data.size(); pos += piece)
    hash.update(data.data() + pos, std::min(piece, data.size() - pos));

  hash.finish(out);
  return util::toHex(out, sizeof(out));
}

} // unnamed namespace

// FIPS 180-4 examples ("abc" and the empty message).
TEST("SHA test vectors") {
  const util::Bytes abc = util::toBytes("abc");
  const util::Bytes empty;
  CHECK_EQ(digest<util::Sha1>(abc, 3),
           "a9993e364706816aba3e25717850c26c9cd0d89d");
  CHECK_EQ(digest<util::Sha1>(empty, 1),
           "da39a3ee5e6b4b0d3255bfef95601890afd80709");
  CHECK_EQ(digest<util::Sha256>(abc, 3),
           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK_EQ(digest<util::Sha256>(empty, 1),
           "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK_EQ(digest<util::Sha384>(abc, 3),
           "cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed"
           "8086072ba1e7cc2358baeca134c825a7");
}

// Python's hashlib is the reference for messages around the block sizes and
// for the same message in pieces of every size.
TEST("SHA digests agree with hashlib") {
  harness::requirePython();
  std::vector<size_t> sizes;

  for (size_t size = 0; size <= 300; size++)
    sizes.push_back(size);

  sizes.push_back(1000);
  sizes.push_back(65536 + 7);

  std::string want;
  std::string got;

  for (size_t size : sizes) {
    const util::Bytes data = pattern(size);
    got += digest<util::Sha1>(data, 1000000) + " " +
           digest<util::Sha256>(data, 1000000) + " " +
           digest<util::Sha384>(data, 1000000) + "\n";

    // Pieces must not change the result.
    for (size_t piece : {size_t(1), size_t(3), size_t(63), size_t(64),
                         size_t(65), size_t(127), size_t(128), size_t(129)}) {
      ut::Context context(std::to_string(size) + " bytes in pieces of " +
                          std::to_string(piece));
      CHECK_EQ(digest<util::Sha1>(data, piece),
               digest<util::Sha1>(data, 1000000));
      CHECK_EQ(digest<util::Sha256>(data, piece),
               digest<util::Sha256>(data, 1000000));
      CHECK_EQ(digest<util::Sha384>(data, piece),
               digest<util::Sha384>(data, 1000000));
    }
  }

  const ut::RunResult result = harness::runPython(
      "import hashlib, sys\n"
      "for size in sys.argv[1:]:\n"
      "    n = int(size)\n"
      "    d = bytes((i * 31 + n + (i >> 9)) & 255 for i in range(n))\n"
      "    print(hashlib.sha1(d).hexdigest(), hashlib.sha256(d).hexdigest(),\n"
      "          hashlib.sha384(d).hexdigest())\n",
      [&] {
        std::vector<std::string> args;

        for (size_t size : sizes)
          args.push_back(std::to_string(size));

        return args;
      }());
  CHECK_EQ(result.out, got);
}

TEST("a hash can be used for the next message after reset") {
  util::Sha1 hash;
  uint8_t out[util::Sha1::DigestSize];
  hash.update(reinterpret_cast<const uint8_t *>("junk"), 4);
  hash.reset();
  hash.update(reinterpret_cast<const uint8_t *>("abc"), 3);
  hash.finish(out);
  CHECK_EQ(util::toHex(out, sizeof(out)),
           "a9993e364706816aba3e25717850c26c9cd0d89d");
}
