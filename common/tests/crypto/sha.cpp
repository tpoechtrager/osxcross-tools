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

#include "common/base/util/bytes.h"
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

// Selects the generic code for as long as the object lives.
class GenericSha {
public:
  GenericSha() { crypto::builtin::useGenericSha(true); }
  ~GenericSha() { crypto::builtin::useGenericSha(false); }
};

void checkVectors() {
  const util::Bytes abc = util::toBytes("abc");
  const util::Bytes empty;
  CHECK_EQ(digest<crypto::builtin::Sha1>(abc, 3),
           "a9993e364706816aba3e25717850c26c9cd0d89d");
  CHECK_EQ(digest<crypto::builtin::Sha1>(empty, 1),
           "da39a3ee5e6b4b0d3255bfef95601890afd80709");
  CHECK_EQ(digest<crypto::builtin::Sha256>(abc, 3),
           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK_EQ(digest<crypto::builtin::Sha256>(empty, 1),
           "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK_EQ(digest<crypto::builtin::Sha384>(abc, 3),
           "cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed"
           "8086072ba1e7cc2358baeca134c825a7");
  CHECK_EQ(digest<crypto::builtin::Sha512>(abc, 3),
           "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
           "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");

  // NIST: the 448-bit message of FIPS 180-4 (two blocks after padding).
  const util::Bytes long448 = util::toBytes(
      "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq");
  CHECK_EQ(digest<crypto::builtin::Sha1>(long448, 56),
           "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
  CHECK_EQ(digest<crypto::builtin::Sha256>(long448, 56),
           "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

// Python's hashlib is the reference for messages around the block sizes and
// for the same message in pieces of every size.
void checkAgainstHashlib() {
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
    got += digest<crypto::builtin::Sha1>(data, 1000000) + " " +
           digest<crypto::builtin::Sha256>(data, 1000000) + " " +
           digest<crypto::builtin::Sha384>(data, 1000000) + " " +
           digest<crypto::builtin::Sha512>(data, 1000000) + "\n";

    // Pieces must not change the result.
    for (size_t piece : {size_t(1), size_t(3), size_t(63), size_t(64),
                         size_t(65), size_t(127), size_t(128), size_t(129)}) {
      ut::Context context(std::to_string(size) + " bytes in pieces of " +
                          std::to_string(piece));
      CHECK_EQ(digest<crypto::builtin::Sha1>(data, piece),
               digest<crypto::builtin::Sha1>(data, 1000000));
      CHECK_EQ(digest<crypto::builtin::Sha256>(data, piece),
               digest<crypto::builtin::Sha256>(data, 1000000));
      CHECK_EQ(digest<crypto::builtin::Sha384>(data, piece),
               digest<crypto::builtin::Sha384>(data, 1000000));
      CHECK_EQ(digest<crypto::builtin::Sha512>(data, piece),
               digest<crypto::builtin::Sha512>(data, 1000000));
    }
  }

  const ut::RunResult result = harness::runPython(
      "import hashlib, sys\n"
      "for size in sys.argv[1:]:\n"
      "    n = int(size)\n"
      "    d = bytes((i * 31 + n + (i >> 9)) & 255 for i in range(n))\n"
      "    print(hashlib.sha1(d).hexdigest(), hashlib.sha256(d).hexdigest(),\n"
      "          hashlib.sha384(d).hexdigest(),\n"
      "          hashlib.sha512(d).hexdigest())\n",
      [&] {
        std::vector<std::string> args;

        for (size_t size : sizes)
          args.push_back(std::to_string(size));

        return args;
      }());
  CHECK_EQ(result.out, got);
}

} // unnamed namespace

// FIPS 180-4 examples ("abc" and the empty message).
TEST("SHA test vectors") {
  checkVectors();
}

TEST("SHA test vectors with the generic code") {
  const GenericSha generic;
  CHECK_EQ(std::string(crypto::builtin::getShaImplementation()), "generic");
  checkVectors();
}

TEST("SHA digests agree with hashlib") {
  checkAgainstHashlib();
}

TEST("SHA digests agree with hashlib with the generic code") {
  const GenericSha generic;
  checkAgainstHashlib();
}

// The CPU decides which code the other tests use; this one compares the two
// for messages of random lengths.
TEST("SHA-NI gives the digests of the generic code") {
  const std::string best = crypto::builtin::getShaImplementation();

  if (best == "generic")
    SKIP("this CPU or build has no SHA extensions: only the generic code runs");

  uint32_t seed = 12345;

  for (int n = 0; n < 200; n++) {
    seed = seed * 1103515245u + 12345u;
    const size_t size = (seed >> 8) % 5000;
    const util::Bytes data = pattern(size);
    const size_t piece = 1 + ((seed >> 4) % 200);
    ut::Context context(std::to_string(size) + " bytes in pieces of " +
                        std::to_string(piece));
    const std::string sha1 = digest<crypto::builtin::Sha1>(data, piece);
    const std::string sha256 = digest<crypto::builtin::Sha256>(data, piece);
    const GenericSha generic;
    CHECK_EQ(digest<crypto::builtin::Sha1>(data, piece), sha1);
    CHECK_EQ(digest<crypto::builtin::Sha256>(data, piece), sha256);
  }
}

// OSXCROSS_TOOLS_SHA=generic leaves the generic code in use.
TEST("OSXCROSS_TOOLS_SHA=generic selects the generic code") {
  if (ut::isSubRun()) {
    CHECK_EQ(std::string(crypto::builtin::getShaImplementation()), "generic");
    return;
  }

  const ut::RunResult result =
      ut::runThisTestInNewProcess({"OSXCROSS_TOOLS_SHA=generic"});
  CHECK_EQ(result.exitCode, 0);
}

TEST("a hash can be used for the next message after reset") {
  crypto::builtin::Sha1 hash;
  uint8_t out[crypto::builtin::Sha1::DigestSize];
  hash.update(reinterpret_cast<const uint8_t *>("junk"), 4);
  hash.reset();
  hash.update(reinterpret_cast<const uint8_t *>("abc"), 3);
  hash.finish(out);
  CHECK_EQ(util::toHex(out, sizeof(out)),
           "a9993e364706816aba3e25717850c26c9cd0d89d");
}
