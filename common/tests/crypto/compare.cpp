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

// The builtin backend against the OpenSSL backend on random keys and
// messages: RSA PKCS#1 v1.5 and ECDSA with RFC 6979 nonces are
// deterministic, so both must give the same bytes. The RSA keys come from
// openssl genpkey. See random-input.h for longer runs.

#include "common/crypto/crypto.h"

#include <algorithm>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/tests/crypto/random-input.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const char *const P384Order =
    "ffffffffffffffffffffffffffffffffffffffffffffffffc7634d81f4372ddf"
    "581a0db248b0a77aecec196accc52973";

const char *const P256Order =
    "ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551";

const crypto::HashAlgorithm Algorithms[] = {crypto::SHA1, crypto::SHA256,
                                            crypto::SHA384, crypto::SHA512};

struct Backends {
  const crypto::Backend *builtin;
  const crypto::Backend *openssl;
};

Backends requireBackends() {
  Backends backends;
  backends.builtin = crypto::findBackend("builtin");
  backends.openssl = crypto::findBackend("openssl");

  if (!backends.builtin || !backends.openssl)
    SKIP("needs both the builtin and the OpenSSL backend");

  return backends;
}

util::Bytes hex(const std::string &text) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(text, bytes));
  return bytes;
}

// Random digests, and digests at the edges: all zeros, all ones, and for
// ECDSA the values around the order n, which bits2octets reduces.
std::vector<util::Bytes> makeDigests(std::mt19937 &random,
                                     crypto::HashAlgorithm algorithm,
                                     size_t count) {
  const size_t size = crypto::getDigestSize(algorithm);
  std::vector<util::Bytes> digests;
  digests.push_back(util::Bytes(size, 0x00));
  digests.push_back(util::Bytes(size, 0xff));

  if (size >= 32) {
    for (const char *last : {"50", "51", "52"}) {
      util::Bytes digest = hex(std::string(P256Order, 62) + last);
      digest.resize(size, 0x5a);
      digests.push_back(digest);
    }
  }

  while (digests.size() < count)
    digests.push_back(randominput::randomBytes(random, size));

  return digests;
}

// Flips one random bit.
util::Bytes corrupt(std::mt19937 &random, util::Bytes bytes) {
  bytes[random() % bytes.size()] ^= static_cast<uint8_t>(1u << random() % 8);
  return bytes;
}

std::string describe(crypto::HashAlgorithm algorithm,
                     const util::Bytes &digest) {
  return std::string(crypto::getHashAlgorithmName(algorithm)) + " digest " +
         util::toHex(digest);
}

crypto::RSAPrivateKey readRSAKey(const std::string &path) {
  std::map<std::string, util::Bytes> fields = harness::readKeyFields(path);
  crypto::RSAPrivateKey key;
  key.modulus = fields["modulus"];
  key.publicExponent = fields["publicExponent"];
  key.privateExponent = fields["privateExponent"];
  key.prime1 = fields["prime1"];
  key.prime2 = fields["prime2"];
  key.exponent1 = fields["exponent1"];
  key.exponent2 = fields["exponent2"];
  key.coefficient = fields["coefficient"];
  REQUIRE(!key.modulus.empty() && !key.coefficient.empty());
  return key;
}

// Signs with both backends and checks that each verifies the signature of
// the other and rejects a changed one. The keys stay in ut::tmpDir(),
// which is kept if the test fails.
void compareRSA(const std::string &bits, unsigned salt, size_t keyCount) {
  const Backends backends = requireBackends();
  std::mt19937 random = randominput::makeRandom(salt);

  for (size_t i = 0; i < keyCount; ++i) {
    const std::string name = "rsa" + bits + "-" + std::to_string(i) + ".pem";
    const crypto::RSAPrivateKey key =
        readRSAKey(harness::generateKey("rsa:" + bits, name));
    crypto::RSAPublicKey publicKey;
    publicKey.modulus = key.modulus;
    publicKey.publicExponent = key.publicExponent;

    for (crypto::HashAlgorithm algorithm : Algorithms) {
      for (const util::Bytes &digest : makeDigests(random, algorithm, 8)) {
        ut::Context context(name + " " + describe(algorithm, digest));
        util::Bytes expected, signature;
        std::string error;
        REQUIRE(backends.openssl->signRSA(key, algorithm, digest.data(),
                                          digest.size(), expected, error));
        REQUIRE(backends.builtin->signRSA(key, algorithm, digest.data(),
                                          digest.size(), signature, error));
        CHECK_EQ(util::toHex(signature), util::toHex(expected));
        CHECK(backends.builtin->verifyRSA(publicKey, algorithm,
                                          digest.data(), digest.size(),
                                          expected, error));
        CHECK(backends.openssl->verifyRSA(publicKey, algorithm,
                                          digest.data(), digest.size(),
                                          signature, error));

        const util::Bytes changed = corrupt(random, signature);
        CHECK(!backends.builtin->verifyRSA(publicKey, algorithm,
                                           digest.data(), digest.size(),
                                           changed, error));
        CHECK(!backends.openssl->verifyRSA(publicKey, algorithm,
                                           digest.data(), digest.size(),
                                           changed, error));
      }
    }
  }
}

void compareECDSA(crypto::Curve curve, const char *orderHex, unsigned seed) {
  const Backends backends = requireBackends();
  std::mt19937 random = randominput::makeRandom(seed);
  const util::Bytes order = hex(orderHex);
  const size_t size = crypto::getCurveFieldSize(curve);
  std::vector<util::Bytes> scalars;

  // The smallest and largest scalars, then random ones below n.
  scalars.push_back(hex("01"));
  scalars.push_back(hex("02"));
  scalars.push_back(hex(std::string(orderHex, 2 * size - 2) + "50"));

  while (scalars.size() < 100 * randominput::rounds()) {
    util::Bytes scalar = randominput::randomBytes(random, size);

    // Of two byte strings of the same length, the smaller one is also the
    // smaller big-endian number.
    if (scalar < order && scalar != util::Bytes(size, 0))
      scalars.push_back(scalar);
  }

  for (const util::Bytes &scalar : scalars) {
    crypto::ECPrivateKey key;
    key.curve = curve;
    key.scalar = scalar;
    crypto::ECPublicKey publicKey, expectedPublicKey;
    std::string error;
    ut::Context keyContext("d = " + util::toHex(scalar));
    REQUIRE(backends.openssl->deriveECPublicKey(key, expectedPublicKey,
                                                error));
    REQUIRE(backends.builtin->deriveECPublicKey(key, publicKey, error));
    CHECK_EQ(util::toHex(publicKey.x), util::toHex(expectedPublicKey.x));
    CHECK_EQ(util::toHex(publicKey.y), util::toHex(expectedPublicKey.y));

    for (crypto::HashAlgorithm algorithm : Algorithms) {
      for (const util::Bytes &digest : makeDigests(random, algorithm, 6)) {
        ut::Context context(describe(algorithm, digest));
        util::Bytes expected, signature;
        REQUIRE(backends.openssl->signECDSA(key, algorithm, digest.data(),
                                            digest.size(), expected, error));
        REQUIRE(backends.builtin->signECDSA(key, algorithm, digest.data(),
                                            digest.size(), signature, error));

        // OpenSSL before 3.2 and LibreSSL use random nonces; their
        // signatures are checked by verification only.
        util::Bytes again;
        REQUIRE(backends.openssl->signECDSA(key, algorithm, digest.data(),
                                            digest.size(), again, error));

        if (expected == again)
          CHECK_EQ(util::toHex(signature), util::toHex(expected));

        CHECK(backends.builtin->verifyECDSA(publicKey, algorithm,
                                            digest.data(), digest.size(),
                                            expected, error));
        CHECK(backends.openssl->verifyECDSA(publicKey, algorithm,
                                            digest.data(), digest.size(),
                                            signature, error));

        const util::Bytes changed = corrupt(random, signature);
        CHECK(!backends.builtin->verifyECDSA(publicKey, algorithm,
                                             digest.data(), digest.size(),
                                             changed, error));
        CHECK(!backends.openssl->verifyECDSA(publicKey, algorithm,
                                             digest.data(), digest.size(),
                                             changed, error));
      }
    }
  }
}

} // unnamed namespace

TEST("hashes of random messages in random pieces") {
  const Backends backends = requireBackends();
  std::mt19937 random = randominput::makeRandom(1);

  for (unsigned long i = 0; i < 200 * randominput::rounds(); ++i) {
    // Mostly a few blocks; sometimes much more.
    const size_t size = random() % 10 ? random() % 600 : random() % 100000;
    const util::Bytes message = randominput::randomBytes(random, size);

    for (crypto::HashAlgorithm algorithm : Algorithms) {
      ut::Context context(std::string(crypto::getHashAlgorithmName(
                              algorithm)) +
                          " of " + std::to_string(size) + " bytes");
      std::unique_ptr<crypto::Hasher> builtin =
          backends.builtin->createHasher(algorithm);
      std::unique_ptr<crypto::Hasher> openssl =
          backends.openssl->createHasher(algorithm);
      REQUIRE(builtin && openssl);

      for (size_t offset = 0; offset < size;) {
        const size_t piece = std::min<size_t>(random() % 300, size - offset);
        builtin->update(message.data() + offset, piece);
        openssl->update(message.data() + offset, piece);
        offset += piece;
      }

      util::Bytes a(crypto::getDigestSize(algorithm));
      util::Bytes b(a.size());
      builtin->finish(a.data());
      openssl->finish(b.data());
      CHECK_EQ(util::toHex(a), util::toHex(b));
    }
  }
}

TEST("RSA 2048 signatures are the same") {
  compareRSA("2048", 2, 4 * randominput::rounds());
}

TEST("RSA 3072 signatures are the same") {
  compareRSA("3072", 3, 2 * randominput::rounds());
}

TEST("RSA 4096 signatures are the same") {
  compareRSA("4096", 4, randominput::rounds());
}


TEST("ECDSA P-256 signatures and public keys are the same") {
  compareECDSA(crypto::P256, P256Order, 5);
}

TEST("ECDSA P-384 signatures and public keys are the same") {
  compareECDSA(crypto::P384, P384Order, 6);
}
