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

// The block ciphers of common/crypto/crypto.h for every backend that is
// compiled in: the examples of FIPS 197 and NIST SP 800-38A, a DES example
// of the literature, and the openssl tool on random keys.

#include "common/crypto/crypto.h"

#include <string>

#include "common/base/util/bytes.h"
#include "common/tests/crypto/random-input.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

util::Bytes hex(const std::string &text) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(text, bytes));
  return bytes;
}

std::string decrypt(const crypto::Backend &backend,
                    crypto::BlockCipher cipher, const std::string &key,
                    const std::string &iv, const std::string &input) {
  util::Bytes output;
  std::string error;
  REQUIRE(backend.decryptCBC(cipher, hex(key), hex(iv), hex(input), output,
                             error));
  return util::toHex(output);
}

} // unnamed namespace

TEST("block sizes") {
  CHECK_EQ(crypto::getBlockSize(crypto::AES), 16u);
  CHECK_EQ(crypto::getBlockSize(crypto::TRIPLE_DES), 8u);
  CHECK_EQ(crypto::getBlockSize(crypto::RC2), 8u);
  CHECK_EQ(crypto::getBlockSize(crypto::UNKNOWN_BLOCK_CIPHER), 0u);
}

TEST("AES: the examples of FIPS 197, appendix C") {
  const std::string zero(32, '0');

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    CHECK_EQ(decrypt(*backend, crypto::AES,
                     "000102030405060708090a0b0c0d0e0f", zero,
                     "69c4e0d86a7b0430d8cdb78070b4c55a"),
             "00112233445566778899aabbccddeeff");
    CHECK_EQ(decrypt(*backend, crypto::AES,
                     "000102030405060708090a0b0c0d0e0f1011121314151617",
                     zero, "dda97ca4864cdfe06eaf70a0ec0d7191"),
             "00112233445566778899aabbccddeeff");
    CHECK_EQ(decrypt(*backend, crypto::AES,
                     "000102030405060708090a0b0c0d0e0f"
                     "101112131415161718191a1b1c1d1e1f",
                     zero, "8ea2b7ca516745bfeafc49904b496089"),
             "00112233445566778899aabbccddeeff");
  }
}

TEST("AES: CBC examples of NIST SP 800-38A, F.2") {
  const std::string iv = "000102030405060708090a0b0c0d0e0f";
  const std::string plain = "6bc1bee22e409f96e93d7e117393172a"
                            "ae2d8a571e03ac9c9eb76fac45af8e51";

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    CHECK_EQ(decrypt(*backend, crypto::AES,
                     "2b7e151628aed2a6abf7158809cf4f3c", iv,
                     "7649abac8119b246cee98e9b12e9197d"
                     "5086cb9b507219ee95db113a917678b2"),
             plain);
    CHECK_EQ(decrypt(*backend, crypto::AES,
                     "8e73b0f7da0e6452c810f32b809079e5"
                     "62f8ead2522c6b7b",
                     iv,
                     "4f021db243bc633d7178183a9fa071e8"
                     "b4d9ada9ad7dedf4e5e738763f69145a"),
             plain);
    CHECK_EQ(decrypt(*backend, crypto::AES,
                     "603deb1015ca71be2b73aef0857d7781"
                     "1f352c073b6108d72d9810a30914dff4",
                     iv,
                     "f58c4c04d6e5f1ba779eabfb5f7bfbd6"
                     "9cfc4e967edb808d679f777bc6702c7d"),
             plain);
  }
}

TEST("triple DES with three equal keys is DES") {
  // The DES example of J. Orlin Grabbe, "The DES Algorithm Illustrated".
  const std::string key = "133457799bbcdff1";

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    CHECK_EQ(decrypt(*backend, crypto::TRIPLE_DES, key + key + key,
                     "0000000000000000", "85e813540f0ab405"),
             "0123456789abcdef");
  }
}

TEST("CBC decryption of random data is the same as with the openssl tool") {
  harness::requireOpenSSL();
  std::mt19937 random = randominput::makeRandom(0x6362);
  const struct {
    crypto::BlockCipher cipher;
    size_t keySize;
    const char *name;
  } ciphers[] = {
      {crypto::AES, 16, "aes-128-cbc"},
      {crypto::AES, 24, "aes-192-cbc"},
      {crypto::AES, 32, "aes-256-cbc"},
      {crypto::TRIPLE_DES, 24, "des-ede3-cbc"},
      // The PKCS#12 schemes with 40 and 128 bits.
      {crypto::RC2, 5, "rc2-40-cbc"},
      {crypto::RC2, 16, "rc2-cbc"},
  };

  for (const auto &entry : ciphers) {
    ut::Context context(entry.name);
    const size_t blockSize = crypto::getBlockSize(entry.cipher);
    const util::Bytes key = randominput::randomBytes(random, entry.keySize);
    const util::Bytes iv = randominput::randomBytes(random, blockSize);
    const util::Bytes plain =
        randominput::randomBytes(random, blockSize * 37);
    const std::string in = ut::tmpDir() + "/plain";
    const std::string out = ut::tmpDir() + "/encrypted";
    REQUIRE(ut::writeFile(in, util::toString(plain)));
    std::vector<std::string> command = {
        "enc", "-e", std::string("-") + entry.name, "-nopad", "-K",
        util::toHex(key), "-iv", util::toHex(iv), "-in", in, "-out", out};

    // LibreSSL has no providers and needs none for these ciphers.
    if (harness::isOpenSSL3())
      command.insert(command.end(),
                     {"-provider", "legacy", "-provider", "default"});

    harness::runOpenSSL(command);
    std::string encrypted;
    REQUIRE(ut::readFile(out, encrypted));

    for (const crypto::Backend *backend : crypto::getBackends()) {
      ut::Context backendContext(backend->getName());
      util::Bytes output;
      std::string error;
      CHECK(backend->decryptCBC(entry.cipher, key, iv,
                                util::toBytes(encrypted), output, error));
      CHECK_EQ(error, "");
      CHECK(output == plain);
    }
  }
}

TEST("wrong key sizes and partial blocks are errors") {
  const util::Bytes iv8(8), iv16(16), block8(8), block16(16);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    util::Bytes output;
    std::string error;
    CHECK(!backend->decryptCBC(crypto::AES, util::Bytes(20), iv16, block16,
                               output, error));
    CHECK_EQ(error, "unsupported cipher or key size");
    CHECK(!backend->decryptCBC(crypto::TRIPLE_DES, util::Bytes(16), iv8,
                               block8, output, error));
    CHECK(!backend->decryptCBC(crypto::RC2, util::Bytes(), iv8, block8,
                               output, error));
    CHECK(!backend->decryptCBC(crypto::RC2, util::Bytes(129), iv8, block8,
                               output, error));
    CHECK(!backend->decryptCBC(crypto::UNKNOWN_BLOCK_CIPHER, util::Bytes(16),
                               iv16, block16, output, error));
    error.clear();
    CHECK(!backend->decryptCBC(crypto::AES, util::Bytes(16), iv16,
                               util::Bytes(17), output, error));
    CHECK_CONTAINS(error, "block size");
    CHECK(!backend->decryptCBC(crypto::AES, util::Bytes(16), iv8, block16,
                               output, error));
    CHECK(backend->decryptCBC(crypto::AES, util::Bytes(16), iv16,
                              util::Bytes(), output, error));
    CHECK(output.empty());
  }
}
