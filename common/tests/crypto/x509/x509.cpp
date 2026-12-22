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

#include "common/crypto/x509/x509.h"

#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

util::Bytes readDER(const std::vector<std::string> &command) {
  const std::string out = ut::tmpDir() + "/out.der";
  std::vector<std::string> args = command;
  args.insert(args.end(), {"-outform", "DER", "-out", out});
  harness::runOpenSSL(args);
  std::string data;
  REQUIRE(ut::readFile(out, data));
  return util::toBytes(data);
}

// The command that writes an RSA key in PKCS#1, the only form of LibreSSL.
std::vector<std::string> traditionalRSA(const std::string &path) {
  std::vector<std::string> command = {"rsa", "-in", path};

  if (harness::isOpenSSL3())
    command.push_back("-traditional");

  return command;
}

x509::Certificate readCertificate(const std::string &pem) {
  x509::Certificate certificate;
  std::string error;
  REQUIRE(x509::parseCertificate(readDER({"x509", "-in", pem}), certificate,
                                 error));
  return certificate;
}

} // unnamed namespace

TEST("a P-384 certificate signed with SHA-384 by openssl") {
  harness::runOpenSSL({"req", "-new", "-x509", "-newkey", "ec", "-pkeyopt",
                       "ec_paramgen_curve:secp384r1", "-pkeyopt",
                       "ec_param_enc:named_curve", "-sha384", "-nodes",
                       "-subj", "/CN=Test", "-keyout", "key.pem", "-out",
                       "cert.pem"});
  x509::Certificate cert = readCertificate("cert.pem");
  REQUIRE(cert.ecKey.curve == crypto::P384);
  std::string error;
  CHECK(x509::isSignedBy(cert, cert, error));
  util::Bytes signature;
  REQUIRE(x509::decodeECDSASignature(cert.signature, crypto::P384, signature));
  const util::Bytes digest = crypto::hash(crypto::SHA384, cert.tbs);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    CHECK(backend->verifyECDSA(cert.ecKey, crypto::SHA384, digest.data(),
                               digest.size(), signature, error));
  }

  cert.signature.push_back(0);
  CHECK(!x509::isSignedBy(cert, cert, error));
}

TEST("the fields of certificates") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const x509::Certificate leaf = readCertificate(pki.leafPEM);
  const x509::Certificate intermediate =
      readCertificate(pki.intermediatePEM);
  const x509::Certificate root = readCertificate(pki.rootPEM);

  CHECK_EQ(leaf.commonName, "Developer ID Application: Test (TEAM123456)");
  CHECK_EQ(leaf.subject.at("OU"), "TEAM123456");
  CHECK_EQ(leaf.subject.at("C"), "US");
  CHECK_EQ(util::toHex(leaf.serial), "03");
  CHECK(leaf.keyType == x509::RSA_KEY);
  CHECK_EQ(leaf.extensions.count("1.2.840.113635.100.6.1.13"), 1u);
  CHECK_EQ(leaf.policies.count("1.2.840.113635.100.5.1"), 1u);
  // codeSigning, from extendedKeyUsage=critical,codeSigning.
  CHECK(leaf.extendedKeyUsages ==
        std::set<std::string>{"1.3.6.1.5.5.7.3.3"});
  CHECK(root.extendedKeyUsages.empty());
  CHECK_EQ(intermediate.extensions.count("1.2.840.113635.100.6.2.6"), 1u);
  CHECK(leaf.notAfter > leaf.notBefore);

  // The modulus that openssl prints.
  const std::string modulus =
      harness::runOpenSSL({"x509", "-in", pki.leafPEM, "-noout",
                           "-modulus"})
          .out;
  std::string hex = util::toHex(leaf.rsaKey.modulus);

  for (char &c : hex)
    c = static_cast<char>(toupper(c));

  CHECK_EQ(modulus, "Modulus=" + hex + "\n");

  const std::string fingerprint =
      harness::runOpenSSL({"x509", "-in", pki.leafPEM, "-noout",
                           "-fingerprint", "-sha1"})
          .out;
  std::string colons;

  for (size_t i = 0; i < 40; i += 2)
    colons += (i ? ":" : "") + x509::getFingerprint(leaf).substr(i, 2);

  CHECK_CONTAINS(fingerprint, colons);

  std::string error;
  CHECK(x509::isSignedBy(leaf, intermediate, error));
  CHECK(x509::isSignedBy(intermediate, root, error));
  CHECK(x509::isSignedBy(root, root, error));
  CHECK(!x509::isSignedBy(leaf, root, error));

  x509::Certificate changed = leaf;
  changed.tbs[changed.tbs.size() / 2] ^= 1;
  CHECK(!x509::isSignedBy(changed, intermediate, error));
}

TEST("an EC leaf key") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const x509::Certificate leaf = readCertificate(pki.leafPEM);
  CHECK(leaf.keyType == x509::EC_KEY);
  CHECK_EQ(leaf.ecKey.x.size(), 32u);

  x509::PrivateKey key;
  std::string error;
  REQUIRE(x509::parsePrivateKey(readDER({"pkey", "-in", pki.leafKey}), key,
                                error));
  CHECK(key.type == x509::EC_KEY);
  CHECK(x509::matches(key, leaf));

  // SEC 1 (openssl ec) instead of PKCS#8.
  REQUIRE(x509::parsePrivateKey(readDER({"ec", "-in", pki.leafKey}), key,
                                error));
  CHECK(x509::matches(key, leaf));
}

TEST("private keys in PKCS#8 and PKCS#1") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const x509::Certificate leaf = readCertificate(pki.leafPEM);
  const x509::Certificate root = readCertificate(pki.rootPEM);
  x509::PrivateKey key;
  std::string error;
  REQUIRE(x509::parsePrivateKey(readDER({"pkey", "-in", pki.leafKey}), key,
                                error));
  CHECK(key.type == x509::RSA_KEY);
  CHECK(x509::matches(key, leaf));
  CHECK(!x509::matches(key, root));

  REQUIRE(x509::parsePrivateKey(
      readDER(traditionalRSA(pki.leafKey)), key, error));
  CHECK(x509::matches(key, leaf));

  CHECK(!x509::parsePrivateKey(util::toBytes("junk"), key, error));
}

TEST("identities of PEM and PKCS#12 files") {
  const harness::TestPKI pki = harness::makeTestPKI();

  for (const std::string &path : {pki.identityPEM, pki.identityP12}) {
    ut::Context context(path);
    std::string data;
    REQUIRE(ut::readFile(path, data));
    x509::KeyFile contents;
    std::string error;
    REQUIRE(x509::readKeyFile(util::toBytes(data), "secret", contents,
                              error) == x509::PKCS12_OK);
    const std::vector<x509::Identity> identities =
        x509::buildIdentities(contents);
    REQUIRE(identities.size() == 1);
    REQUIRE(identities[0].chain.size() == 3);
    CHECK_EQ(identities[0].chain[0].commonName,
             "Developer ID Application: Test (TEAM123456)");
    CHECK_EQ(identities[0].chain[1].commonName, "Test Developer ID CA");
    CHECK_EQ(identities[0].chain[2].commonName, "Test Root CA");
  }
}

TEST("PEM files") {
  std::vector<std::pair<std::string, util::Bytes>> blocks;
  std::string error;
  REQUIRE(x509::parsePEM("junk\n-----BEGIN A B-----\nAAEC\n-----END A B-----"
                         "\n-----BEGIN C-----\n/w==\n-----END C-----\n",
                         blocks, error));
  REQUIRE(blocks.size() == 2);
  CHECK_EQ(blocks[0].first, "A B");
  CHECK_EQ(util::toHex(blocks[0].second), "000102");
  CHECK_EQ(util::toHex(blocks[1].second), "ff");

  CHECK(!x509::parsePEM("-----BEGIN X-----\nAA==\n", blocks, error));
  CHECK(!x509::parsePEM("-----BEGIN ENCRYPTED PRIVATE KEY-----\nAA==\n"
                        "-----END ENCRYPTED PRIVATE KEY-----\n",
                        blocks, error));
  CHECK_CONTAINS(error, "encrypted PEM keys are not supported");
}
