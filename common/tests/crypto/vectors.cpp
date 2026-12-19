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

// Every backend against published test vectors: NIST CAVP for SHA, RSA and
// ECDSA, and Wycheproof for RSA and ECDSA (see vectors/convert.py).

#include "common/crypto/crypto.h"

#include <string>

#include "common/base/util/bytes.h"
#include "common/tests/crypto/vector-file.h"
#include "test-framework/test.h"

using vectorfile::Record;

namespace {

std::string context(const crypto::Backend &backend, const Record &record) {
  return std::string(backend.getName()) + " " + record.where();
}

// The hash of a section such as "SHA256ShortMsg".
crypto::HashAlgorithm shaSectionAlgorithm(const std::string &section) {
  return vectorfile::parseHashAlgorithm(
      section.substr(0, section.find_first_not_of("0123456789", 3)));
}

crypto::RSAPrivateKey rsaPrivateKey(const Record &record) {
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

crypto::RSAPublicKey rsaPublicKey(const Record &record) {
  crypto::RSAPublicKey key;
  key.modulus = record.bytes("n");
  key.publicExponent = record.bytes("e");
  return key;
}

crypto::ECPublicKey ecPublicKey(const Record &record) {
  crypto::ECPublicKey key;
  key.curve = crypto::P256;
  key.x = record.bytes("Qx");
  key.y = record.bytes("Qy");
  return key;
}

// The Wycheproof results: "acceptable" allows both outcomes.
void checkResult(const Record &record, bool verified,
                 const std::string &error) {
  const std::string &result = record.get("Result");

  if (result == "valid") {
    CHECK(verified);
    CHECK_EQ(error, "");
  } else if (result == "invalid") {
    CHECK(!verified);
    CHECK(!error.empty());
  } else {
    CHECK_EQ(result, "acceptable");
  }
}

} // unnamed namespace

//
// SHA
//

TEST("SHA: NIST short and long messages") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record : vectorfile::read("nist-sha.txt", "MD")) {
      if (record.section.find("Monte") != std::string::npos)
        continue;

      ut::Context where(context(*backend, record));
      util::Bytes message = record.bytes("Msg");
      // A message of length 0 is written as "00".
      message.resize(std::stoul(record.get("Len")) / 8);
      const crypto::HashAlgorithm algorithm =
          shaSectionAlgorithm(record.section);
      REQUIRE(algorithm != crypto::UNKNOWN_HASH_ALGORITHM);
      CHECK_EQ(util::toHex(vectorfile::digest(*backend, algorithm, message)),
               record.get("MD"));
    }
  }
}

// SHAVS, 6.4: each checkpoint is the last of 1000 hashes, each over the
// three digests before it.
TEST("SHA: NIST Monte Carlo") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    std::string section;
    util::Bytes seed;

    for (const Record &record : vectorfile::read("nist-sha.txt", "MD")) {
      if (record.section.find("Monte") == std::string::npos)
        continue;

      ut::Context where(context(*backend, record));
      const crypto::HashAlgorithm algorithm =
          shaSectionAlgorithm(record.section);
      REQUIRE(algorithm != crypto::UNKNOWN_HASH_ALGORITHM);

      if (record.section != section) {
        section = record.section;
        seed = record.bytes("Seed");
      }

      util::Bytes md0 = seed, md1 = seed, md2 = seed;

      for (int i = 0; i < 1000; ++i) {
        util::Bytes message = md0;
        util::append(message, md1);
        util::append(message, md2);
        md0 = md1;
        md1 = md2;
        md2 = vectorfile::digest(*backend, algorithm, message);
      }

      seed = md2;
      CHECK_EQ(util::toHex(md2), record.get("MD"));
    }
  }
}

//
// RSA
//

TEST("RSA: NIST PKCS#1 v1.5 signatures") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record : vectorfile::read("nist-rsa-siggen.txt", "S")) {
      ut::Context where(context(*backend, record));
      const crypto::HashAlgorithm algorithm =
          vectorfile::parseHashAlgorithm(record.get("SHAAlg"));
      const util::Bytes digest =
          vectorfile::digest(*backend, algorithm, record.bytes("Msg"));
      util::Bytes signature;
      std::string error;
      CHECK(backend->signRSA(rsaPrivateKey(record), algorithm, digest.data(),
                             digest.size(), signature, error));
      CHECK_EQ(util::toHex(signature), record.get("S"));
      CHECK(backend->verifyRSA(rsaPublicKey(record), algorithm,
                               digest.data(), digest.size(), signature,
                               error));
      CHECK_EQ(error, "");
    }
  }
}

// A wrong CRT value gives a wrong result, which the backends notice with
// the public exponent; then they sign with d alone.
TEST("RSA: NIST signatures with wrong CRT values") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record : vectorfile::read("nist-rsa-siggen.txt", "S")) {
      ut::Context where(context(*backend, record));
      const crypto::HashAlgorithm algorithm =
          vectorfile::parseHashAlgorithm(record.get("SHAAlg"));
      const util::Bytes digest =
          vectorfile::digest(*backend, algorithm, record.bytes("Msg"));

      for (int field = 0; field < 3; ++field) {
        crypto::RSAPrivateKey key = rsaPrivateKey(record);
        util::Bytes &value = field == 0   ? key.exponent1
                             : field == 1 ? key.exponent2
                                          : key.coefficient;
        value.back() ^= 0x02;
        util::Bytes signature;
        std::string error;
        CHECK(backend->signRSA(key, algorithm, digest.data(), digest.size(),
                               signature, error));
        CHECK_EQ(util::toHex(signature), record.get("S"));
      }
    }
  }
}

// The builtin backend signs with d alone if a key has no CRT values.
TEST("RSA: NIST signatures with d alone") {
  const crypto::Backend *backend = crypto::findBackend("builtin");
  REQUIRE(backend != nullptr);

  for (const Record &record : vectorfile::read("nist-rsa-siggen.txt", "S")) {
    ut::Context where(record.where());
    crypto::RSAPrivateKey key = rsaPrivateKey(record);
    key.prime1.clear();
    key.prime2.clear();
    key.exponent1.clear();
    key.exponent2.clear();
    key.coefficient.clear();
    const crypto::HashAlgorithm algorithm =
        vectorfile::parseHashAlgorithm(record.get("SHAAlg"));
    const util::Bytes digest =
        vectorfile::digest(*backend, algorithm, record.bytes("Msg"));
    util::Bytes signature;
    std::string error;
    CHECK(backend->signRSA(key, algorithm, digest.data(), digest.size(),
                           signature, error));
    CHECK_EQ(util::toHex(signature), record.get("S"));
  }
}

TEST("RSA: NIST PKCS#1 v1.5 verification") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record :
         vectorfile::read("nist-rsa-sigver.txt", "Result")) {
      ut::Context where(context(*backend, record));
      const crypto::HashAlgorithm algorithm =
          vectorfile::parseHashAlgorithm(record.get("SHAAlg"));
      const util::Bytes digest =
          vectorfile::digest(*backend, algorithm, record.bytes("Msg"));
      std::string error;
      const bool verified =
          backend->verifyRSA(rsaPublicKey(record), algorithm, digest.data(),
                             digest.size(), record.bytes("S"), error);
      // "P (0 )" or "F (3 - Signature changed )".
      CHECK_EQ(verified, record.get("Result")[0] == 'P');
      CHECK_EQ(error.empty(), verified);
    }
  }
}

TEST("RSA: Wycheproof signatures") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record :
         vectorfile::read("wycheproof-rsa-sign.txt", "Result")) {
      ut::Context where(context(*backend, record) + " #" + record.get("Id"));
      const crypto::HashAlgorithm algorithm = vectorfile::parseHashAlgorithm(
          record.section.substr(record.section.find(',') + 1));
      const util::Bytes digest =
          vectorfile::digest(*backend, algorithm, record.bytes("Msg"));
      util::Bytes signature;
      std::string error;

      // Every test of these files has a signature; "acceptable" only marks
      // a small modulus or SHA-1.
      CHECK(backend->signRSA(rsaPrivateKey(record), algorithm, digest.data(),
                             digest.size(), signature, error));
      CHECK_EQ(util::toHex(signature), record.get("Sig"));
    }
  }
}

TEST("RSA: Wycheproof verification") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record :
         vectorfile::read("wycheproof-rsa-verify.txt", "Result")) {
      ut::Context where(context(*backend, record) + " #" + record.get("Id"));
      const crypto::HashAlgorithm algorithm = vectorfile::parseHashAlgorithm(
          record.section.substr(record.section.find(',') + 1));
      const util::Bytes digest =
          vectorfile::digest(*backend, algorithm, record.bytes("Msg"));
      std::string error;
      const bool verified =
          backend->verifyRSA(rsaPublicKey(record), algorithm, digest.data(),
                             digest.size(), record.bytes("Sig"), error);
      checkResult(record, verified, error);
    }
  }
}

//
// ECDSA
//

TEST("ECDSA: NIST public keys of private keys") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record :
         vectorfile::read("nist-ecdsa-keypair.txt", "Qy")) {
      ut::Context where(context(*backend, record));
      crypto::ECPrivateKey key;
      key.curve = crypto::P256;
      key.scalar = record.bytes("d");
      crypto::ECPublicKey publicKey;
      std::string error;
      REQUIRE(backend->deriveECPublicKey(key, publicKey, error));
      CHECK_EQ(util::toHex(publicKey.x), record.get("Qx"));
      CHECK_EQ(util::toHex(publicKey.y), record.get("Qy"));
    }
  }
}

// The NIST signatures use random nonces, so they can only be verified.
TEST("ECDSA: NIST signatures") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record : vectorfile::read("nist-ecdsa-siggen.txt",
                                                 "S")) {
      ut::Context where(context(*backend, record));
      const crypto::HashAlgorithm algorithm = vectorfile::parseHashAlgorithm(
          record.section.substr(record.section.find(',') + 1));
      const util::Bytes digest =
          vectorfile::digest(*backend, algorithm, record.bytes("Msg"));
      util::Bytes signature = record.bytes("R");
      util::append(signature, record.bytes("S"));
      std::string error;
      CHECK(backend->verifyECDSA(ecPublicKey(record), algorithm,
                                 digest.data(), digest.size(), signature,
                                 error));
      CHECK_EQ(error, "");

      crypto::ECPrivateKey key;
      key.curve = crypto::P256;
      key.scalar = record.bytes("d");
      crypto::ECPublicKey publicKey;
      REQUIRE(backend->deriveECPublicKey(key, publicKey, error));
      CHECK_EQ(util::toHex(publicKey.x), record.get("Qx"));
      CHECK_EQ(util::toHex(publicKey.y), record.get("Qy"));
    }
  }
}

TEST("ECDSA: NIST verification") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record :
         vectorfile::read("nist-ecdsa-sigver.txt", "Result")) {
      ut::Context where(context(*backend, record));
      const crypto::HashAlgorithm algorithm = vectorfile::parseHashAlgorithm(
          record.section.substr(record.section.find(',') + 1));
      const util::Bytes digest =
          vectorfile::digest(*backend, algorithm, record.bytes("Msg"));
      util::Bytes signature = record.bytes("R");
      util::append(signature, record.bytes("S"));
      std::string error;
      const bool verified =
          backend->verifyECDSA(ecPublicKey(record), algorithm, digest.data(),
                               digest.size(), signature, error);
      CHECK_EQ(verified, record.get("Result")[0] == 'P');
      CHECK_EQ(error.empty(), verified);
    }
  }
}

// The keys of the public key validation vectors with result F are out of
// range or not on the curve, so no signature can be valid with them.
TEST("ECDSA: NIST invalid public keys") {
  const util::Bytes digest(32, 0x11);
  const util::Bytes signature(64, 0x22);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record :
         vectorfile::read("nist-ecdsa-pkv.txt", "Result")) {
      ut::Context where(context(*backend, record));

      if (record.get("Result")[0] != 'F')
        continue;

      std::string error;
      CHECK(!backend->verifyECDSA(ecPublicKey(record), crypto::SHA256,
                                  digest.data(), digest.size(), signature,
                                  error));
      CHECK(!error.empty());
    }
  }
}

TEST("ECDSA: Wycheproof verification") {
  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Record &record :
         vectorfile::read("wycheproof-ecdsa-p256.txt", "Result")) {
      ut::Context where(context(*backend, record) + " #" + record.get("Id"));
      const util::Bytes digest = vectorfile::digest(
          *backend, vectorfile::parseHashAlgorithm(record.section),
          record.bytes("Msg"));
      std::string error;
      const bool verified = backend->verifyECDSA(
          ecPublicKey(record), vectorfile::parseHashAlgorithm(record.section),
          digest.data(), digest.size(), record.bytes("Sig"), error);
      checkResult(record, verified, error);
    }
  }
}
