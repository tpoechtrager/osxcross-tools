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

#include "cms/cms.h"

#include "crypto/crypto.h"
#include "der/der.h"
#include "framework/files.h"
#include "framework/test.h"
#include "harness/certificates.h"
#include "harness/openssl.h"

namespace {

x509::Identity readIdentity(const harness::TestPKI &pki) {
  std::string data, error;
  REQUIRE(ut::readFile(pki.identityPEM, data));
  x509::KeyFile contents;
  REQUIRE(x509::readKeyFile(util::toBytes(data), "", contents, error) ==
          x509::PKCS12_OK);
  const std::vector<x509::Identity> identities =
      x509::buildIdentities(contents);
  REQUIRE(identities.size() == 1);
  return identities.front();
}

std::vector<cms::CodeDirectoryHash> hashesOf(const util::Bytes &content) {
  cms::CodeDirectoryHash sha1, sha256;
  sha1.hashType = 1;
  sha1.hash = crypto::hash(crypto::SHA1, content);
  sha256.hashType = 2;
  sha256.hash = crypto::hash(crypto::SHA256, content);
  return {sha1, sha256};
}

} // unnamed namespace

TEST("SignedData that openssl cms -verify accepts") {
  for (const char *keyType : {"rsa:2048", "ec:P-256"}) {
    ut::Context context(keyType);
    const harness::TestPKI pki = harness::makeTestPKI(keyType, keyType + 3);
    const x509::Identity identity = readIdentity(pki);
    const util::Bytes content = util::toBytes("the CodeDirectory");
    util::Bytes der;
    std::string error;
    REQUIRE(cms::sign(identity, content, hashesOf(content), 1700000000, der,
                      error));

    const std::string dir = pki.dir + "/";
    REQUIRE(ut::writeFile(dir + "sig.der", util::toString(der)));
    REQUIRE(ut::writeFile(dir + "content", util::toString(content)));
    const ut::RunResult result = harness::runOpenSSL(
        {"cms", "-verify", "-binary", "-inform", "DER", "-in",
         dir + "sig.der", "-content", dir + "content", "-CAfile",
         pki.rootPEM, "-purpose", "any", "-out", dir + "out"});
    CHECK_CONTAINS(result.err, "Verification successful");

    const std::string attributes =
        harness::runOpenSSL({"asn1parse", "-inform", "DER", "-in",
                             dir + "sig.der"})
            .out;
    CHECK_CONTAINS(attributes, ":1.2.840.113635.100.9.1");
    CHECK_CONTAINS(attributes, ":1.2.840.113635.100.9.2");
    CHECK_CONTAINS(attributes, ":signingTime");
    CHECK_CONTAINS(attributes, "UTCTIME           :231114221320Z");

    cms::SignedData data;
    REQUIRE(cms::verify(der, content, data, error));
    CHECK_EQ(data.signingTime, 1700000000);
    REQUIRE(data.chain.size() == 3);
    CHECK_EQ(data.chain[0].commonName,
             "Developer ID Application: Test (TEAM123456)");
    CHECK_EQ(data.chain[2].commonName, "Test Root CA");
    REQUIRE(data.cdHashes.size() == 2);
    util::Bytes sha256 = crypto::hash(crypto::SHA256, content);
    sha256.resize(20);
    CHECK(data.cdHashes[1] == sha256);

    CHECK(!cms::verify(der, util::toBytes("other"), data, error));
    CHECK_EQ(error, "the CMS signature does not match the CodeDirectory");

    util::Bytes changed = der;
    changed[changed.size() - 10] ^= 1;
    CHECK(!cms::verify(changed, content, data, error));
  }
}

TEST("the CDHashes property list") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const util::Bytes content = util::toBytes("cd");
  util::Bytes der;
  std::string error;
  REQUIRE(cms::sign(readIdentity(pki), content, hashesOf(content), 0, der,
                    error));
  const std::string text = util::toString(der);
  CHECK_CONTAINS(text, "<key>cdhashes</key>\n\t<array>\n\t\t<data>\n");
}

TEST("SignedData in the layout of Apple's codesign") {
  // Apple's codesign on macOS 26 wrote indefinite lengths for ContentInfo,
  // its [0], SignedData and the encapsulated content, SHA-256 with NULL
  // parameters, sha256WithRSAEncryption and the certificates in DER order.
  const harness::TestPKI pki = harness::makeTestPKI();
  const x509::Identity identity = readIdentity(pki);
  const util::Bytes content = util::toBytes("the CodeDirectory");
  util::Bytes ber;
  std::string error;
  REQUIRE(cms::sign(identity, content, hashesOf(content), 1700000000, ber,
                    error));
  REQUIRE(ut::writeFile(pki.dir + "/sig.der", util::toString(ber)));
  const std::string parsed =
      harness::runOpenSSL({"asn1parse", "-inform", "DER", "-in",
                           pki.dir + "/sig.der"})
          .out;
  CHECK_EQ(ut::countOf(parsed, "l=inf"), 4u);
  // The signature algorithm of the signer follows its attributes.
  CHECK(parsed.rfind(":sha256WithRSAEncryption") >
        parsed.rfind(":1.2.840.113635.100.9.1"));

  // SHA-256 with NULL parameters (300d 0609 608648016503040201 0500) in
  // digestAlgorithms and in the SignerInfo, never without.
  const std::string hex = util::toHex(ber);
  CHECK_EQ(ut::countOf(hex, "300d06096086480165030402010500"), 2u);
  CHECK_EQ(ut::countOf(hex, "300b0609608648016503040201"), 0u);

  // The same in DER is read, too.
  util::Bytes der;
  REQUIRE(der::convertBER(ber, der));
  REQUIRE(der != ber);
  cms::SignedData data;
  REQUIRE(cms::verify(der, content, data, error));
  CHECK_EQ(data.signingTime, 1700000000);
  REQUIRE(data.chain.size() == 3u);
  CHECK_EQ(data.chain[0].commonName,
           "Developer ID Application: Test (TEAM123456)");

  // The certificates are sorted by their encodings.
  REQUIRE(data.certificates.size() == 3u);
  CHECK(data.certificates[0].der < data.certificates[1].der);
  CHECK(data.certificates[1].der < data.certificates[2].der);
}
