/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

// Malformed keys, digests and signatures for every backend. The sanitizers
// of the test build turn a crash or an out-of-bounds access into a
// failure; the checks below hold for any input:
//
// - a method that fails sets an error, and one that succeeds leaves it
//   alone (src/crypto/crypto.h),
// - an RSA signature has the size of the modulus, an ECDSA signature 64
//   bytes,
// - a changed key, digest or signature does not verify.
//
// See random-input.h for longer runs.

#include "crypto/crypto.h"

#include <algorithm>
#include <string>
#include <vector>

#include "crypto/random-input.h"
#include "crypto/vector-file.h"
#include "framework/test.h"
#include "util/bytes.h"

using randominput::randomBytes;

namespace {

const char *const Unchanged = "unchanged";

const crypto::HashAlgorithm Algorithms[] = {
    crypto::SHA1, crypto::SHA256, crypto::SHA384,
    crypto::UNKNOWN_HASH_ALGORITHM};

const char *const P256Order =
    "ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551";
const char *const P256Prime =
    "ffffffff00000001000000000000000000000000ffffffffffffffffffffffff";

util::Bytes hex(const std::string &text) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(text, bytes));
  return bytes;
}

// Checks the error contract of src/crypto/crypto.h after a call that
// started with error == Unchanged.
void checkError(bool succeeded, const std::string &error) {
  if (succeeded)
    CHECK_EQ(error, Unchanged);
  else
    CHECK(!error.empty() && error != Unchanged);
}

// One of: the original value, empty, zeros, one, random bytes, the value
// with a flipped bit, with leading zeros, or with a byte more or less.
util::Bytes mutate(std::mt19937 &random, const util::Bytes &value) {
  util::Bytes result = value;

  switch (random() % 9) {
  case 0:
    result.clear();
    break;
  case 1:
    result.assign(random() % 40, 0);
    break;
  case 2:
    result.assign(1, 1);
    break;
  case 3:
    result = randomBytes(random, random() % 140);
    break;
  case 4:
    if (!result.empty())
      result[random() % result.size()] ^=
          static_cast<uint8_t>(1u << random() % 8);
    break;
  case 5:
    result.insert(result.begin(), random() % 3 + 1, 0);
    break;
  case 6:
    result.push_back(static_cast<uint8_t>(random()));
    break;
  case 7:
    if (!result.empty())
      result.pop_back();
    break;
  default:
    break;
  }

  return result;
}

util::Bytes makeDigest(std::mt19937 &random,
                       crypto::HashAlgorithm algorithm) {
  size_t size = crypto::getDigestSize(algorithm);

  // Now and then a digest of the wrong size.
  if (random() % 8 == 0)
    size = random() % 70;

  return randomBytes(random, size);
}

// The 1024-bit key of the first Wycheproof signing test.
crypto::RSAPrivateKey baseRSAKey() {
  const vectorfile::Record record =
      vectorfile::read("wycheproof-rsa-sign.txt", "Result").front();
  crypto::RSAPrivateKey key;
  key.modulus = record.bytes("n");
  key.publicExponent = record.bytes("e");
  key.privateExponent = record.bytes("d");
  key.prime1 = record.bytes("p");
  key.prime2 = record.bytes("q");
  key.exponent1 = record.bytes("dP");
  key.exponent2 = record.bytes("dQ");
  key.coefficient = record.bytes("qInv");
  return key;
}

size_t significantSize(const util::Bytes &value) {
  size_t zeros = 0;

  while (zeros < value.size() && value[zeros] == 0)
    ++zeros;

  return value.size() - zeros;
}

// Whether two big-endian numbers are equal; leading zeros do not count.
bool isSameNumber(const util::Bytes &a, const util::Bytes &b) {
  return significantSize(a) == significantSize(b) &&
         std::equal(a.end() - significantSize(a), a.end(),
                    b.end() - significantSize(b));
}

} // unnamed namespace

TEST("RSA: malformed keys, digests and signatures") {
  const crypto::RSAPrivateKey base = baseRSAKey();
  std::mt19937 random = randominput::makeRandom(10);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (unsigned long i = 0; i < 300 * randominput::rounds(); ++i) {
      crypto::RSAPrivateKey key = base;

      for (util::Bytes *field :
           {&key.modulus, &key.publicExponent, &key.privateExponent,
            &key.prime1, &key.prime2, &key.exponent1, &key.exponent2,
            &key.coefficient}) {
        if (random() % 4 == 0)
          *field = mutate(random, *field);
      }

      const crypto::HashAlgorithm algorithm = Algorithms[random() % 4];
      const util::Bytes digest = makeDigest(random, algorithm);
      ut::Context context(std::string(backend->getName()) + " round " +
                          std::to_string(i));
      util::Bytes signature;
      std::string error = Unchanged;
      const bool isSigned =
          backend->signRSA(key, algorithm, digest.data(), digest.size(),
                           signature, error);
      checkError(isSigned, error);

      crypto::RSAPublicKey publicKey;
      publicKey.modulus = key.modulus;
      publicKey.publicExponent = key.publicExponent;

      if (isSigned) {
        CHECK_EQ(signature.size(), significantSize(key.modulus));

        // A changed signature never verifies.
        const util::Bytes changed = mutate(random, signature);

        if (changed != signature) {
          error = Unchanged;
          const bool verified =
              backend->verifyRSA(publicKey, algorithm, digest.data(),
                                 digest.size(), changed, error);
          checkError(verified, error);
          CHECK(!verified);
        }
      } else {
        signature = randomBytes(random, random() % 140);
      }

      error = Unchanged;
      checkError(backend->verifyRSA(publicKey, algorithm, digest.data(),
                                    digest.size(), signature, error),
                 error);
    }
  }
}

TEST("ECDSA: malformed keys, digests, points and signatures") {
  std::mt19937 random = randominput::makeRandom(11);
  const util::Bytes order = hex(P256Order);
  const util::Bytes prime = hex(P256Prime);
  const std::vector<util::Bytes> specialValues = {
      util::Bytes(), util::Bytes(32, 0), hex("01"), order, prime,
      hex(std::string(P256Order, 62) + "50"),
      hex(std::string(P256Order, 62) + "52"), util::Bytes(32, 0xff)};

  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (unsigned long i = 0; i < 300 * randominput::rounds(); ++i) {
      ut::Context context(std::string(backend->getName()) + " round " +
                          std::to_string(i));
      crypto::ECPrivateKey key;
      key.curve = random() % 10 ? crypto::P256 : crypto::UNKNOWN_CURVE;
      key.scalar = random() % 3 ? randomBytes(random, 32)
                                : mutate(random, specialValues[random() % 8]);

      ut::Context keyContext("d = " + util::toHex(key.scalar));
      crypto::ECPublicKey publicKey;
      std::string error = Unchanged;
      const bool derived = backend->deriveECPublicKey(key, publicKey, error);
      checkError(derived, error);

      if (derived) {
        CHECK_EQ(publicKey.x.size(), 32u);
        CHECK_EQ(publicKey.y.size(), 32u);
      }

      const crypto::HashAlgorithm algorithm = Algorithms[random() % 4];
      const util::Bytes digest = makeDigest(random, algorithm);
      util::Bytes signature;
      error = Unchanged;
      const bool isSigned =
          backend->signECDSA(key, algorithm, digest.data(), digest.size(),
                             signature, error);
      checkError(isSigned, error);

      // The scalars out of range are checked below.
      if (isSigned && derived) {
        CHECK_EQ(signature.size(), 64u);
        error = Unchanged;
        CHECK(backend->verifyECDSA(publicKey, algorithm, digest.data(),
                                   digest.size(), signature, error));
        CHECK_EQ(error, Unchanged);

        // Changed signatures and points never verify.
        const util::Bytes changed = mutate(random, signature);
        crypto::ECPublicKey changedKey = publicKey;
        changedKey.x = mutate(random, publicKey.x);
        changedKey.y = mutate(random, publicKey.y);

        if (changed != signature) {
          error = Unchanged;
          const bool verified =
              backend->verifyECDSA(publicKey, algorithm, digest.data(),
                                   digest.size(), changed, error);
          checkError(verified, error);
          CHECK(!verified);
        }

        if (!isSameNumber(changedKey.x, publicKey.x) ||
            !isSameNumber(changedKey.y, publicKey.y)) {
          error = Unchanged;
          const bool verified =
              backend->verifyECDSA(changedKey, algorithm, digest.data(),
                                   digest.size(), signature, error);
          checkError(verified, error);
          CHECK(!verified);
        }
      }

      // Random points and signatures, including r or s out of range.
      crypto::ECPublicKey point;
      point.curve = random() % 10 ? crypto::P256 : crypto::UNKNOWN_CURVE;
      point.x = mutate(random, specialValues[random() % 8]);
      point.y = mutate(random, randomBytes(random, 32));
      util::Bytes randomSignature =
          mutate(random, specialValues[random() % 8]);
      util::append(randomSignature,
                   mutate(random, specialValues[random() % 8]));
      error = Unchanged;
      checkError(backend->verifyECDSA(point, algorithm, digest.data(),
                                      digest.size(), randomSignature, error),
                 error);
    }
  }
}

namespace {

// Zero in several lengths, n, n + 1 and 2^256 - 1.
const char *const ScalarsOutOfRange[] = {
    "",
    "00",
    "0000000000000000000000000000000000000000000000000000000000000000",
    P256Order,
    "ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632552",
    "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};

void checkScalarsOutOfRange(const crypto::Backend &backend) {
  const util::Bytes digest(32, 0x09);

  for (const char *scalar : ScalarsOutOfRange) {
    ut::Context context(std::string(backend.getName()) + " d = " + scalar);
    crypto::ECPrivateKey key;
    key.curve = crypto::P256;
    key.scalar = hex(scalar);
    util::Bytes signature;
    crypto::ECPublicKey publicKey;
    std::string error;
    CHECK(!backend.signECDSA(key, crypto::SHA256, digest.data(),
                             digest.size(), signature, error));
    CHECK(!backend.deriveECPublicKey(key, publicKey, error));
  }
}

} // unnamed namespace

TEST("ECDSA: a private scalar out of range is an error") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    // See the next test.
    if (std::string(backend->getName()) != "openssl")
      checkScalarsOutOfRange(*backend);
  }
}

TEST_XFAIL("the OpenSSL backend signs with d = 0 and with d >= n",
           "ECDSA: the OpenSSL backend rejects a private scalar out of "
           "range") {
  const crypto::Backend *backend = crypto::findBackend("openssl");

  if (!backend)
    SKIP("the OpenSSL backend is not compiled in");

  checkScalarsOutOfRange(*backend);
}
