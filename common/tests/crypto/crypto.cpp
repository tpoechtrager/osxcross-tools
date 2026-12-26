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

// The interface of common/crypto/crypto.h, checked for every backend that is
// compiled in against published test vectors and the openssl tool.

#include "common/crypto/crypto.h"

#include <string>

#include "common/base/util/bytes.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

util::Bytes hex(const std::string &text) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(text, bytes));
  return bytes;
}

std::string digestOf(const crypto::Backend &backend,
                     crypto::HashAlgorithm algorithm,
                     const std::string &data) {
  std::unique_ptr<crypto::Hasher> hasher = backend.createHasher(algorithm);
  REQUIRE(hasher != nullptr);
  util::Bytes digest(crypto::getDigestSize(algorithm));
  hasher->update(data.data(), data.size());
  hasher->finish(digest.data());
  return util::toHex(digest);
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

// The RFC 6979, A.2.5 key (NIST P-256).
crypto::ECPrivateKey rfc6979Key() {
  crypto::ECPrivateKey key;
  key.curve = crypto::P256;
  key.scalar =
      hex("c9afa9d845ba75166b5c215767b1d6934e50c3db36e89b127b8a622b120f6721");
  return key;
}

crypto::ECPublicKey rfc6979PublicKey() {
  crypto::ECPublicKey key;
  key.curve = crypto::P256;
  key.x =
      hex("60fed4ba255a9d31c961eb74c6356d68c049b8923b61fa6ce669622e60f29fb6");
  key.y =
      hex("7903fe1008b8bc99a41ae9e95628bc64f2f1b20c2d7e9f5177a3c294d4462299");
  return key;
}

// The backend that the build chose: the value of CRYPTO, which run.sh passes
// on, else OpenSSL if it is compiled in.
std::string defaultBackend() {
  const char *name = getenv("OSXCROSS_TOOLS_TEST_CRYPTO");

  if (name && *name)
    return name;

  return crypto::findBackend("openssl") ? "openssl" : "builtin";
}

} // unnamed namespace

TEST("the default backend comes first and each one can be found") {
  const std::vector<const crypto::Backend *> backends = crypto::getBackends();
  REQUIRE(!backends.empty());
  CHECK_EQ(backends.front()->getName(), defaultBackend());

  for (const crypto::Backend *backend : backends)
    CHECK(crypto::findBackend(backend->getName()) == backend);

  CHECK(crypto::findBackend("none") == nullptr);
}

TEST("OSXCROSS_TOOLS_CRYPTO selects the backend") {
  if (ut::isSubRun()) {
    crypto::setProgramName("some-tool");
    const char *name = getenv("OSXCROSS_TOOLS_CRYPTO");
    CHECK_EQ(crypto::getBackend().getName(),
             name && *name ? name : defaultBackend());
    return;
  }

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    const ut::RunResult result = ut::runThisTestInNewProcess(
        {std::string("OSXCROSS_TOOLS_CRYPTO=") + backend->getName()});
    CHECK_EQ(result.exitCode, 0);
  }

  const ut::RunResult empty =
      ut::runThisTestInNewProcess({"OSXCROSS_TOOLS_CRYPTO="});
  CHECK_EQ(empty.exitCode, 0);

  const ut::RunResult unknown =
      ut::runThisTestInNewProcess({"OSXCROSS_TOOLS_CRYPTO=none"});
  CHECK_EQ(unknown.exitCode, 1);
  CHECK_CONTAINS(unknown.err, "some-tool: OSXCROSS_TOOLS_CRYPTO: the crypto "
                              "backend 'none' is not compiled in");
}

// RC2 needs the legacy provider of OpenSSL 3, which some systems do not
// install; OPENSSL_MODULES without it gives the same failure.
TEST("a failure of OpenSSL leads to the note about the builtin backend") {
  const crypto::Backend *openssl = crypto::findBackend("openssl");

  if (!openssl || openssl->getLibraryVersion().compare(0, 8, "OpenSSL "))
    SKIP("needs the OpenSSL backend with OpenSSL 3");

  if (ut::isSubRun()) {
    CHECK_EQ(crypto::getLibraryErrorNote(), "");
    util::Bytes output;
    std::string error;
    CHECK(!openssl->decryptCBC(
        crypto::RC2, util::Bytes(5), util::Bytes(8), util::Bytes(8), output,
        error));
    CHECK_CONTAINS(error, "RC2 needs the legacy provider of OpenSSL");
    CHECK_EQ(crypto::getLibraryErrorNote(),
             crypto::findBackend("builtin")
                 ? "note: this error comes from OpenSSL; set "
                   "OSXCROSS_TOOLS_CRYPTO=builtin to use the builtin crypto "
                   "code instead"
                 : "");
    return;
  }

  const ut::RunResult result = ut::runThisTestInNewProcess(
      {"OPENSSL_MODULES=/nonexistent-osxcross-codesign"});
  CHECK_EQ(result.exitCode, 0);
}

TEST("digest sizes and names") {
  CHECK_EQ(crypto::getDigestSize(crypto::SHA1), 20u);
  CHECK_EQ(crypto::getDigestSize(crypto::SHA256), 32u);
  CHECK_EQ(crypto::getDigestSize(crypto::SHA384), 48u);
  CHECK_EQ(crypto::getDigestSize(crypto::SHA512), 64u);
  CHECK_EQ(crypto::getDigestSize(crypto::UNKNOWN_HASH_ALGORITHM), 0u);
  CHECK_EQ(crypto::getHashAlgorithmName(crypto::SHA384), "sha384");
  CHECK_EQ(crypto::getCurveFieldSize(crypto::P256), 32u);
}

// FIPS 180-4 examples ("abc") and the one million "a" of the NIST test
// vectors.
TEST("hashes match the FIPS 180-4 examples") {
  const std::string million(1000000, 'a');

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    CHECK_EQ(digestOf(*backend, crypto::SHA1, "abc"),
             "a9993e364706816aba3e25717850c26c9cd0d89d");
    CHECK_EQ(digestOf(*backend, crypto::SHA256, "abc"),
             "ba7816bf8f01cfea414140de5dae2223"
             "b00361a396177a9cb410ff61f20015ad");
    CHECK_EQ(digestOf(*backend, crypto::SHA384, "abc"),
             "cb00753f45a35e8bb5a03d699ac65007272c32ab0eded163"
             "1a8b605a43ff5bed8086072ba1e7cc2358baeca134c825a7");
    CHECK_EQ(digestOf(*backend, crypto::SHA256, ""),
             "e3b0c44298fc1c149afbf4c8996fb924"
             "27ae41e4649b934ca495991b7852b855");
    CHECK_EQ(digestOf(*backend, crypto::SHA1, million),
             "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
    CHECK_EQ(digestOf(*backend, crypto::SHA256, million),
             "cdc76e5c9914fb9281a1c7e284d73e67"
             "f1809a48a497200e046d39ccc7112cd0");
    CHECK_EQ(digestOf(*backend, crypto::SHA384, million),
             "9d0e1809716474cb086e834e310a4a1ced149e9c00f24852"
             "7972cec5704c2a5b07b8b3dc38ecc4ebae97ddd87f3d8985");
    CHECK(backend->createHasher(crypto::UNKNOWN_HASH_ALGORITHM) == nullptr);
  }
}

TEST("a hasher takes data in pieces and starts over after finish") {
  std::string data;

  for (int i = 0; i < 1000; ++i)
    data += static_cast<char>(i * 7);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (crypto::HashAlgorithm algorithm :
         {crypto::SHA1, crypto::SHA256, crypto::SHA384, crypto::SHA512}) {
      ut::Context context(std::string(backend->getName()) + " " +
                          crypto::getHashAlgorithmName(algorithm));
      const std::string expected = digestOf(*backend, algorithm, data);
      std::unique_ptr<crypto::Hasher> hasher =
          backend->createHasher(algorithm);
      REQUIRE(hasher != nullptr);
      CHECK(hasher->getAlgorithm() == algorithm);
      util::Bytes digest(crypto::getDigestSize(algorithm));

      for (int round = 0; round < 2; ++round) {
        // Pieces of 0, 1, 2, ... bytes cross every block boundary.
        size_t offset = 0;

        for (size_t piece = 0; offset < data.size(); ++piece) {
          const size_t size = std::min(piece, data.size() - offset);
          hasher->update(size ? data.data() + offset : nullptr, size);
          offset += size;
        }

        hasher->finish(digest.data());
        CHECK_EQ(util::toHex(digest), expected);
      }
    }
  }
}

TEST("the hash helpers use the selected backend") {
  CHECK_EQ(util::toHex(crypto::hash(crypto::SHA256, util::toBytes("abc"))),
           "ba7816bf8f01cfea414140de5dae2223"
           "b00361a396177a9cb410ff61f20015ad");
  CHECK(crypto::hash(crypto::UNKNOWN_HASH_ALGORITHM, "x", 1).empty());
}

TEST("RSA signatures are the ones of openssl pkeyutl") {
  const std::string digestFile = ut::tmpDir() + "/digest";

  for (const char *bits : {"2048", "3072", "4096"}) {
    const std::string keyPath =
        harness::generateKey(std::string("rsa:") + bits, "key.pem");
    const crypto::RSAPrivateKey key = readRSAKey(keyPath);
    crypto::RSAPublicKey publicKey;
    publicKey.modulus = key.modulus;
    publicKey.publicExponent = key.publicExponent;

    for (crypto::HashAlgorithm algorithm :
         {crypto::SHA1, crypto::SHA256, crypto::SHA384, crypto::SHA512}) {
      const char *name = crypto::getHashAlgorithmName(algorithm);
      const util::Bytes digest =
          crypto::hash(algorithm, util::toBytes(std::string("data ") + bits));
      REQUIRE(ut::writeFile(digestFile, util::toString(digest)));
      const std::string expected =
          harness::runOpenSSL({"pkeyutl", "-sign", "-inkey", keyPath, "-in",
                      digestFile, "-pkeyopt", std::string("digest:") + name})
              .out;

      for (const crypto::Backend *backend : crypto::getBackends()) {
        ut::Context context(std::string(backend->getName()) + " " + bits +
                            " " + name);
        util::Bytes signature;
        std::string error;
        REQUIRE(backend->signRSA(key, algorithm, digest.data(), digest.size(),
                                 signature, error));
        CHECK_EQ(util::toString(signature), expected);
        CHECK(backend->verifyRSA(publicKey, algorithm, digest.data(),
                                 digest.size(), signature, error));

        signature[signature.size() / 2] ^= 1;
        CHECK(!backend->verifyRSA(publicKey, algorithm, digest.data(),
                                  digest.size(), signature, error));
        CHECK(!error.empty());
      }
    }
  }
}

TEST("RSA keys beyond the limits of the modulus and the exponent") {
  harness::requireOpenSSL();
  const util::Bytes digest = hex(std::string(64, '5'));
  // 2^64 + 13, one bit more than 64.
  const util::Bytes longExponent = hex("01000000000000000d");

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    crypto::RSAPublicKey key;
    std::string error;
    // 4096 bits.
    key.modulus = util::Bytes(512, 0xff);
    key.publicExponent = longExponent;
    CHECK(!backend->verifyRSA(key, crypto::SHA256, digest.data(),
                              digest.size(), util::Bytes(512, 1), error));
    CHECK_EQ(error, "invalid RSA key: the public exponent is too long for a "
                    "modulus of 4096 bits");
    key.modulus = util::Bytes(1025, 0xff);
    key.publicExponent = {0x01, 0x00, 0x01};
    CHECK(!backend->verifyRSA(key, crypto::SHA256, digest.data(),
                              digest.size(), util::Bytes(1025, 1), error));
    CHECK_EQ(error, "RSA keys with a modulus of 8200 bits are not supported");
    // Leading zeros do not count.
    key.modulus = util::Bytes(1025, 0xff);
    key.modulus[0] = 0;
    CHECK(!backend->verifyRSA(key, crypto::SHA256, digest.data(),
                              digest.size(), util::Bytes(1024, 1), error));
    CHECK(error.find("modulus of") == std::string::npos);

    // 1023 bits, one less than the minimum.
    key.modulus = util::Bytes(128, 0xff);
    key.modulus[0] = 0x7f;
    CHECK(!backend->verifyRSA(key, crypto::SHA256, digest.data(),
                              digest.size(), util::Bytes(128, 1), error));
    CHECK_EQ(error, "RSA keys with a modulus of 1023 bits are not supported");
    // 1024 bits.
    key.modulus[0] = 0xff;
    CHECK(!backend->verifyRSA(key, crypto::SHA256, digest.data(),
                              digest.size(), util::Bytes(128, 1), error));
    CHECK(error.find("modulus of") == std::string::npos);
  }

  // A private key of 512 bits does not sign.
  const crypto::RSAPrivateKey small =
      readRSAKey(harness::generateKey("rsa:512", "small.pem"));

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    util::Bytes signature;
    std::string error;
    CHECK(!backend->signRSA(small, crypto::SHA256, digest.data(),
                            digest.size(), signature, error));
    CHECK_EQ(error, "RSA keys with a modulus of 512 bits are not supported");
  }

  // Up to 3072 bits, the exponent may be long.
  const std::string path = ut::tmpDir() + "/long-e.pem";
  harness::runOpenSSL({"genpkey", "-algorithm", "RSA", "-pkeyopt",
                       "rsa_keygen_bits:3072", "-pkeyopt",
                       "rsa_keygen_pubexp:18446744073709551629", "-out",
                       path});
  const crypto::RSAPrivateKey key = readRSAKey(path);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    util::Bytes signature;
    std::string error;
    REQUIRE(backend->signRSA(key, crypto::SHA256, digest.data(), digest.size(),
                             signature, error));
    CHECK(backend->verifyRSA({key.modulus, key.publicExponent}, crypto::SHA256,
                             digest.data(), digest.size(), signature, error));
  }
}

TEST("RSA keys with an exponent or modulus that is not valid") {
  harness::requireOpenSSL();
  const crypto::RSAPrivateKey key =
      readRSAKey(harness::generateKey("rsa:2048", "key.pem"));
  const util::Bytes digest = hex(std::string(64, '5'));
  // With e = 1, the padded digest is its own signature.
  util::Bytes padded = hex("0001" + std::string(2 * (256 - 54), 'f') +
                           "003031300d060960864801650304020105000420" +
                           util::toHex(digest));
  REQUIRE(padded.size() == 256);
  util::Bytes evenModulus = key.modulus;
  evenModulus.back() &= 0xfe;

  struct Case {
    util::Bytes modulus, exponent;
    const char *error;
  };

  for (const Case &entry : std::vector<Case>{
           {key.modulus, {1}, "the public exponent is out of range"},
           {key.modulus, {}, "the public exponent is out of range"},
           {key.modulus, key.modulus, "the public exponent is out of range"},
           {key.modulus, {1, 0, 0}, "the public exponent is even"},
           {evenModulus, {1, 0, 1}, "the modulus is even"},
       }) {
    for (const crypto::Backend *backend : crypto::getBackends()) {
      ut::Context context(std::string(backend->getName()) + " " + entry.error);
      crypto::RSAPublicKey publicKey;
      publicKey.modulus = entry.modulus;
      publicKey.publicExponent = entry.exponent;
      std::string error;
      CHECK(!backend->verifyRSA(publicKey, crypto::SHA256, digest.data(),
                                digest.size(), padded, error));
      CHECK_CONTAINS(error, entry.error);
    }
  }
}

TEST("no signature from a damaged RSA key") {
  harness::requireOpenSSL();
  const crypto::RSAPrivateKey key =
      readRSAKey(harness::generateKey("rsa:2048", "key.pem"));
  const util::Bytes digest = hex(std::string(64, '5'));
  // Bit 100 of d, and of p, dp and both.
  const auto damage = [](util::Bytes value) {
    value[value.size() - 13] ^= 0x10;
    return value;
  };

  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (int variant = 0; variant < 3; ++variant) {
      ut::Context context(std::string(backend->getName()) + " " +
                          std::to_string(variant));
      crypto::RSAPrivateKey damaged = key;
      damaged.privateExponent = damage(key.privateExponent);

      if (variant != 1)
        damaged.prime1 = damage(key.prime1);

      if (variant != 0)
        damaged.exponent1 = damage(key.exponent1);

      util::Bytes signature;
      std::string error;
      CHECK(!backend->signRSA(damaged, crypto::SHA256, digest.data(),
                              digest.size(), signature, error));
      CHECK(signature.empty());
    }

    // With the CRT values alone, a damaged d does not matter.
    crypto::RSAPrivateKey damaged = key;
    damaged.privateExponent = damage(key.privateExponent);
    util::Bytes signature;
    std::string error;
    CHECK(backend->signRSA(damaged, crypto::SHA256, digest.data(),
                           digest.size(), signature, error));
  }
}

TEST("RSA keys with leading zero bytes in their integers") {
  const std::string keyPath = harness::generateKey("rsa:2048", "key.pem");
  crypto::RSAPrivateKey key = readRSAKey(keyPath);
  const util::Bytes digest = crypto::hash(crypto::SHA256, "x", 1);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    util::Bytes expected, signature;
    std::string error;
    REQUIRE(backend->signRSA(key, crypto::SHA256, digest.data(),
                             digest.size(), expected, error));

    crypto::RSAPrivateKey padded = key;

    for (util::Bytes *value :
         {&padded.modulus, &padded.publicExponent, &padded.privateExponent,
          &padded.prime1, &padded.prime2, &padded.exponent1,
          &padded.exponent2, &padded.coefficient})
      value->insert(value->begin(), 2, 0);

    REQUIRE(backend->signRSA(padded, crypto::SHA256, digest.data(),
                             digest.size(), signature, error));
    CHECK(signature == expected);
    CHECK_EQ(signature.size(), 256u);
  }
}

// RFC 6979, A.2.5: P-256 with the message "sample".
TEST("ECDSA signatures match RFC 6979") {
  struct Vector {
    crypto::HashAlgorithm algorithm;
    const char *r;
    const char *s;
  };

  const Vector vectors[] = {
      {crypto::SHA1,
       "61340c88c3aaebeb4f6d667f672ca9759a6ccaa9fa8811313039ee4a35471d32",
       "6d7f147dac089441bb2e2fe8f7a3fa264b9c475098fdcf6e00d7c996e1b8b7eb"},
      {crypto::SHA256,
       "efd48b2aacb6a8fd1140dd9cd45e81d69d2c877b56aaf991c34d0ea84eaf3716",
       "f7cb1c942d657c41d436c7a1b6e29f65f3e900dbb9aff4064dc4ab2f843acda8"},
      {crypto::SHA384,
       "0eafea039b20e9b42309fb1d89e213057cbf973dc0cfc8f129edddc800ef7719",
       "4861f0491e6998b9455193e34e7b0d284ddd7149a74b95b9261f13abde940954"},
  };

  for (const crypto::Backend *backend : crypto::getBackends()) {
    for (const Vector &vector : vectors) {
      ut::Context context(std::string(backend->getName()) + " " +
                          crypto::getHashAlgorithmName(vector.algorithm));
      const util::Bytes digest = crypto::hash(vector.algorithm, "sample", 6);
      util::Bytes signature, again;
      std::string error;
      REQUIRE(backend->signECDSA(rfc6979Key(), vector.algorithm,
                                 digest.data(), digest.size(), signature,
                                 error));
      REQUIRE(backend->signECDSA(rfc6979Key(), vector.algorithm,
                                 digest.data(), digest.size(), again, error));

      // The signature is valid in any case; without RFC 6979 (OpenSSL
      // before 3.2) it is not the one of the RFC.
      CHECK(backend->verifyECDSA(rfc6979PublicKey(), vector.algorithm,
                                 digest.data(), digest.size(), signature,
                                 error));

      if (signature != again)
        SKIP(std::string(backend->getName()) + " has no RFC 6979 nonces");

      CHECK_EQ(util::toHex(signature), std::string(vector.r) + vector.s);
    }
  }
}

// RFC 6979, A.2.6: P-384 with the messages "sample" and "test".
TEST("ECDSA P-384 signatures match RFC 6979") {
  struct Vector {
    crypto::HashAlgorithm algorithm;
    const char *message;
    const char *r;
    const char *s;
  };

  const Vector vectors[] = {
      {crypto::SHA1, "sample",
       "ec748d839243d6fbef4fc5c4859a7dffd7f3abddf7201454"
       "0c16d73309834fa37b9ba002899f6fda3a4a9386790d4eb2",
       "a3bcfa947beef4732bf247ac17f71676cb31a847b9ff0cbc"
       "9c9ed4c1a5b3facf26f49ca031d4857570ccb5ca4424a443"},
      {crypto::SHA256, "sample",
       "21b13d1e013c7fa1392d03c5f99af8b30c570c6f98d4ea8e"
       "354b63a21d3daa33bde1e888e63355d92fa2b3c36d8fb2cd",
       "f3aa443fb107745bf4bd77cb3891674632068a10ca67e3d4"
       "5db2266fa7d1feebefdc63eccd1ac42ec0cb8668a4fa0ab0"},
      {crypto::SHA384, "sample",
       "94edbb92a5ecb8aad4736e56c691916b3f88140666ce9fa7"
       "3d64c4ea95ad133c81a648152e44acf96e36dd1e80fabe46",
       "99ef4aeb15f178cea1fe40db2603138f130e740a19624526"
       "203b6351d0a3a94fa329c145786e679e7b82c71a38628ac8"},
      {crypto::SHA512, "sample",
       "ed0959d5880ab2d869ae7f6c2915c6d60f96507f9cb3e047"
       "c0046861da4a799cfe30f35cc900056d7c99cd7882433709",
       "512c8cceee3890a84058ce1e22dbc2198f42323ce8aca913"
       "5329f03c068e5112dc7cc3ef3446defceb01a45c2667fdd5"},
      {crypto::SHA1, "test",
       "4bc35d3a50ef4e30576f58cd96ce6bf638025ee624004a1f"
       "7789a8b8e43d0678acd9d29876daf46638645f7f404b11c7",
       "d5a6326c494ed3ff614703878961c0fde7b2c278f9a65fd8"
       "c4b7186201a2991695ba1c84541327e966fa7b50f7382282"},
      {crypto::SHA256, "test",
       "6d6defac9ab64dabafe36c6bf510352a4cc27001263638e5"
       "b16d9bb51d451559f918eedaf2293be5b475cc8f0188636b",
       "2d46f3becbcc523d5f1a1256bf0c9b024d879ba9e838144c"
       "8ba6baeb4b53b47d51ab373f9845c0514eefb14024787265"},
      {crypto::SHA384, "test",
       "8203b63d3c853e8d77227fb377bcf7b7b772e97892a80f36"
       "ab775d509d7a5feb0542a7f0812998da8f1dd3ca3cf023db",
       "ddd0760448d42d8a43af45af836fce4de8be06b485e9b61b"
       "827c2f13173923e06a739f040649a667bf3b828246baa5a5"},
      {crypto::SHA512, "test",
       "a0d5d090c9980faf3c2ce57b7ae951d31977dd11c775d314"
       "af55f76c676447d06fb6495cd21b4b6e340fc236584fb277",
       "976984e59b4c77b0e8e4460dca3d9f20e07b9bb1f63beefa"
       "f576f6b2e8b224634a2092cd3792e0159ad9cee37659c736"}};

  crypto::ECPrivateKey key;
  key.curve = crypto::P384;
  key.scalar = hex(
      "6b9d3dad2e1b8c1c05b19875b6659f4de23c3b667bf297ba"
      "9aa47740787137d896d5724e4c70a825f872c9ea60d2edf5");
  const util::Bytes x = hex(
      "ec3a4e415b4e19a4568618029f427fa5da9a8bc4ae92e02e"
      "06aae5286b300c64def8f0ea9055866064a254515480bc13");
  const util::Bytes y = hex(
      "8015d9b72d7d57244ea8ef9ac0c621896708a59367f9dfb9"
      "f54ca84b3f1c9db1288b231c3ae0d4fe7344fd2533264720");

  for (const crypto::Backend *backend : crypto::getBackends()) {
    crypto::ECPublicKey publicKey;
    std::string error;
    REQUIRE(backend->deriveECPublicKey(key, publicKey, error));
    CHECK(publicKey.curve == crypto::P384);
    CHECK_EQ(util::toHex(publicKey.x), util::toHex(x));
    CHECK_EQ(util::toHex(publicKey.y), util::toHex(y));

    for (const Vector &vector : vectors) {
      ut::Context context(std::string(backend->getName()) + " " +
                          crypto::getHashAlgorithmName(vector.algorithm) +
                          " " + vector.message);
      const util::Bytes digest = crypto::hash(
          vector.algorithm, util::toBytes(vector.message));
      util::Bytes signature, again;
      REQUIRE(backend->signECDSA(key, vector.algorithm, digest.data(),
                                 digest.size(), signature, error));
      REQUIRE(backend->signECDSA(key, vector.algorithm, digest.data(),
                                 digest.size(), again, error));
      CHECK(backend->verifyECDSA(publicKey, vector.algorithm, digest.data(),
                                 digest.size(), signature, error));

      if (signature != again)
        SKIP(std::string(backend->getName()) + " has no RFC 6979 nonces");

      CHECK_EQ(util::toHex(signature), std::string(vector.r) + vector.s);
    }
  }
}

// RFC 6979, A.2.6, "sample" with SHA-384.
TEST("ECDSA verifies a P-384 signature") {
  crypto::ECPublicKey key;
  key.curve = crypto::P384;
  key.x = hex("ec3a4e415b4e19a4568618029f427fa5da9a8bc4ae92e02e"
              "06aae5286b300c64def8f0ea9055866064a254515480bc13");
  key.y = hex("8015d9b72d7d57244ea8ef9ac0c621896708a59367f9dfb9"
              "f54ca84b3f1c9db1288b231c3ae0d4fe7344fd2533264720");
  const util::Bytes signature = hex(
      "94edbb92a5ecb8aad4736e56c691916b3f88140666ce9fa73d64c4ea95ad133c"
      "81a648152e44acf96e36dd1e80fabe46"
      "99ef4aeb15f178cea1fe40db2603138f130e740a19624526203b6351d0a3a94f"
      "a329c145786e679e7b82c71a38628ac8");
  const util::Bytes digest = crypto::hash(crypto::SHA384,
                                          util::toBytes("sample"));
  CHECK_EQ(crypto::getCurveFieldSize(key.curve), 48u);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    std::string error;
    CHECK(backend->verifyECDSA(key, crypto::SHA384, digest.data(),
                               digest.size(), signature, error));
    util::Bytes changed = signature;
    changed.back() ^= 1;
    CHECK(!backend->verifyECDSA(key, crypto::SHA384, digest.data(),
                                digest.size(), changed, error));
    crypto::ECPublicKey invalid = key;
    invalid.y.back() ^= 1;
    CHECK(!backend->verifyECDSA(invalid, crypto::SHA384, digest.data(),
                                digest.size(), signature, error));
  }
}

TEST("ECDSA verification rejects wrong signatures and points") {
  const util::Bytes digest = crypto::hash(crypto::SHA256, "sample", 6);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    util::Bytes signature;
    std::string error;
    REQUIRE(backend->signECDSA(rfc6979Key(), crypto::SHA256, digest.data(),
                               digest.size(), signature, error));

    util::Bytes wrong = signature;
    wrong[5] ^= 0x80;
    CHECK(!backend->verifyECDSA(rfc6979PublicKey(), crypto::SHA256,
                                digest.data(), digest.size(), wrong, error));
    CHECK(!error.empty());

    wrong.assign(signature.begin(), signature.end() - 1);
    CHECK(!backend->verifyECDSA(rfc6979PublicKey(), crypto::SHA256,
                                digest.data(), digest.size(), wrong, error));

    crypto::ECPublicKey offCurve = rfc6979PublicKey();
    offCurve.y.back() ^= 1;
    CHECK(!backend->verifyECDSA(offCurve, crypto::SHA256, digest.data(),
                                digest.size(), signature, error));
    CHECK(!error.empty());
  }
}

TEST("the EC public key is the one of openssl") {
  harness::requireOpenSSL3();
  const std::string keyPath = harness::generateKey("ec:P-256", "key.pem");
  std::map<std::string, util::Bytes> fields = harness::readKeyFields(keyPath);
  crypto::ECPrivateKey key;
  key.curve = crypto::P256;
  key.scalar = fields["priv"];
  REQUIRE(fields["pub"].size() == 65);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    crypto::ECPublicKey publicKey;
    std::string error;
    REQUIRE(backend->deriveECPublicKey(key, publicKey, error));
    CHECK(publicKey.curve == crypto::P256);
    CHECK_EQ(util::toHex(publicKey.x) + util::toHex(publicKey.y),
             util::toHex(fields["pub"]).substr(2));

    REQUIRE(backend->deriveECPublicKey(rfc6979Key(), publicKey, error));
    CHECK(publicKey.x == rfc6979PublicKey().x);
    CHECK(publicKey.y == rfc6979PublicKey().y);

    crypto::ECPrivateKey zero;
    zero.curve = crypto::P256;
    zero.scalar.assign(32, 0);
    CHECK(!backend->deriveECPublicKey(zero, publicKey, error));
  }
}

TEST("a digest of the wrong size or an unknown algorithm fails") {
  const util::Bytes digest(31, 0);
  crypto::RSAPrivateKey rsa;
  crypto::RSAPublicKey rsaPublic;

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    util::Bytes signature;
    std::string error;
    CHECK(!backend->signECDSA(rfc6979Key(), crypto::SHA256, digest.data(),
                              digest.size(), signature, error));
    CHECK(!error.empty());
    error.clear();
    CHECK(!backend->signRSA(rsa, crypto::UNKNOWN_HASH_ALGORITHM,
                            digest.data(), digest.size(), signature, error));
    CHECK(!error.empty());
    error.clear();
    CHECK(!backend->verifyRSA(rsaPublic, crypto::SHA256, digest.data(),
                              digest.size(), signature, error));
    CHECK(!error.empty());

    crypto::ECPrivateKey noCurve = rfc6979Key();
    noCurve.curve = crypto::UNKNOWN_CURVE;
    const util::Bytes good(32, 1);
    error.clear();
    CHECK(!backend->signECDSA(noCurve, crypto::SHA256, good.data(),
                              good.size(), signature, error));
    CHECK(!error.empty());
  }
}
