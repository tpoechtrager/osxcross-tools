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

// HMAC and the key derivations of common/crypto/kdf.h for every backend that
// is compiled in, against Python's hmac and hashlib and the PKCS12KDF of
// the openssl tool.

#include "common/crypto/kdf.h"

#include <sstream>
#include <string>

#include "common/base/util/bytes.h"
#include "common/tests/crypto/random-input.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/python.h"
#include "test-framework/test.h"

namespace {

util::Bytes hex(const std::string &text) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(text, bytes));
  return bytes;
}

const crypto::HashAlgorithm Algorithms[] = {crypto::SHA1, crypto::SHA256,
                                            crypto::SHA384, crypto::SHA512};

// The value of the openssl kdf PKCS12KDF, without the colons.
std::string opensslPKCS12Key(crypto::HashAlgorithm algorithm,
                             const util::Bytes &password,
                             const util::Bytes &salt, uint32_t iterations,
                             int purpose, size_t size) {
  const std::string out =
      harness::runOpenSSL(
          {"kdf", "-keylen", std::to_string(size), "-kdfopt",
           std::string("digest:") + crypto::getHashAlgorithmName(algorithm),
           "-kdfopt", "hexpass:" + util::toHex(password), "-kdfopt",
           "hexsalt:" + util::toHex(salt), "-kdfopt",
           "iter:" + std::to_string(iterations), "-kdfopt",
           "id:" + std::to_string(purpose), "PKCS12KDF"})
          .out;
  std::string result;

  for (char c : out) {
    if (isxdigit(static_cast<unsigned char>(c)))
      result += static_cast<char>(tolower(c));
  }

  return result;
}

} // unnamed namespace

TEST("HMAC and PBKDF2 are the same as with Python") {
  harness::requirePython();
  std::mt19937 random = randominput::makeRandom(0x6b6466);
  std::ostringstream script;
  std::vector<std::string> expected;
  script << "import hashlib, hmac\n";

  struct Case {
    crypto::HashAlgorithm algorithm;
    util::Bytes key, data;
    uint32_t iterations;
    size_t size;
  };
  std::vector<Case> cases;

  for (crypto::HashAlgorithm algorithm : Algorithms) {
    // Keys longer than a block are hashed first.
    for (size_t keySize : {0, 5, 64, 65, 128, 129, 200}) {
      Case entry;
      entry.algorithm = algorithm;
      entry.key = randominput::randomBytes(random, keySize);
      entry.data = randominput::randomBytes(random, keySize * 3 + 1);
      entry.iterations = static_cast<uint32_t>(1 + keySize % 7 * 300);
      entry.size = 1 + keySize % 3 * 50;
      cases.push_back(entry);
    }
  }

  for (const Case &entry : cases) {
    const char *name = crypto::getHashAlgorithmName(entry.algorithm);
    script << "print(hmac.new(bytes.fromhex('" << util::toHex(entry.key)
           << "'), bytes.fromhex('" << util::toHex(entry.data) << "'), '"
           << name << "').hexdigest())\n";
    script << "print(hashlib.pbkdf2_hmac('" << name << "', bytes.fromhex('"
           << util::toHex(entry.key) << "'), bytes.fromhex('"
           << util::toHex(entry.data) << "'), " << entry.iterations << ", "
           << entry.size << ").hex())\n";
  }

  std::istringstream lines(harness::runPython(script.str()).out);

  for (const Case &entry : cases) {
    std::string hmacLine, pbkdf2Line;
    REQUIRE(std::getline(lines, hmacLine) && std::getline(lines, pbkdf2Line));

    for (const crypto::Backend *backend : crypto::getBackends()) {
      ut::Context context(std::string(backend->getName()) + " " +
                          crypto::getHashAlgorithmName(entry.algorithm) +
                          " key size " + std::to_string(entry.key.size()));
      CHECK_EQ(util::toHex(crypto::hmac(*backend, entry.algorithm, entry.key,
                                        entry.data)),
               hmacLine);
      CHECK_EQ(util::toHex(crypto::pbkdf2(*backend, entry.algorithm,
                                          entry.key, entry.data,
                                          entry.iterations, entry.size)),
               pbkdf2Line);
    }
  }
}

TEST("the PKCS#12 key derivation is the same as with openssl") {
  harness::requireOpenSSL3();
  std::mt19937 random = randominput::makeRandom(0x703132);
  // "smeg" as a BMPString with the terminating zero.
  const util::Bytes smeg = hex("0073006d006500670000");

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    CHECK_EQ(util::toHex(crypto::derivePKCS12Key(
                 *backend, crypto::SHA1, smeg, hex("0a58cf64530d823f"), 1, 1,
                 24)),
             opensslPKCS12Key(crypto::SHA1, smeg, hex("0a58cf64530d823f"), 1,
                              1, 24));
  }

  for (crypto::HashAlgorithm algorithm : Algorithms) {
    // Passwords and salts shorter and longer than a block of the hash, and
    // results longer than one digest.
    for (size_t size : {2, 10, 66, 130, 300}) {
      const util::Bytes password = randominput::randomBytes(random, size);
      const util::Bytes salt = randominput::randomBytes(random, size % 70 + 1);
      const uint32_t iterations = static_cast<uint32_t>(1 + size * 7);
      const int purpose = static_cast<int>(1 + size % 3);
      const size_t keySize = size % 100 + 8;
      const std::string expected = opensslPKCS12Key(
          algorithm, password, salt, iterations, purpose, keySize);

      for (const crypto::Backend *backend : crypto::getBackends()) {
        ut::Context context(std::string(backend->getName()) + " " +
                            crypto::getHashAlgorithmName(algorithm) + " " +
                            std::to_string(size));
        CHECK_EQ(util::toHex(crypto::derivePKCS12Key(
                     *backend, algorithm, password, salt, iterations,
                     static_cast<uint8_t>(purpose), keySize)),
                 expected);
      }
    }
  }
}

TEST("the PKCS#12 key derivation with an empty password") {
  harness::requireOpenSSL3();
  // RFC 7292, B.2: an empty password contributes nothing. Some programs
  // encode it as two zero bytes instead, which gives another key.
  const std::string expected = opensslPKCS12Key(
      crypto::SHA256, util::Bytes(), hex("0102"), 2, 1, 32);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    CHECK_EQ(util::toHex(crypto::derivePKCS12Key(
                 *backend, crypto::SHA256, util::Bytes(), hex("0102"), 2, 1,
                 32)),
             expected);
    CHECK_NE(util::toHex(crypto::derivePKCS12Key(
                 *backend, crypto::SHA256, util::Bytes(2), hex("0102"), 2, 1,
                 32)),
             expected);
  }
}
