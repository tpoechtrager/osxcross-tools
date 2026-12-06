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
  std::vector<x509::Identity> identities;
  REQUIRE(x509::readIdentities(util::toBytes(data), "", identities, error));
  REQUIRE(identities.size() == 1);
  return identities.front();
}

// The encoding with an indefinite length.
util::Bytes indefinite(uint8_t tag, const util::Bytes &content) {
  util::Bytes out = {tag, 0x80};
  out.insert(out.end(), content.begin(), content.end());
  out.push_back(0);
  out.push_back(0);
  return out;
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

TEST("SignedData with indefinite lengths, as Apple's codesign writes it") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const x509::Identity identity = readIdentity(pki);
  const util::Bytes content = util::toBytes("the CodeDirectory");
  util::Bytes der;
  std::string error;
  REQUIRE(cms::sign(identity, content, hashesOf(content), 1700000000, der,
                    error));

  // ContentInfo, its [0] and SignedData with indefinite lengths.
  der::Reader top(der);
  der::Element contentInfo, type, wrapper, signedData;
  REQUIRE(top.read(der::TagSequence, contentInfo));
  der::Reader contentReader(contentInfo);
  REQUIRE(contentReader.read(der::TagOID, type));
  REQUIRE(contentReader.read(der::contextTag(0, true), wrapper));
  der::Reader wrapperReader(wrapper);
  REQUIRE(wrapperReader.read(der::TagSequence, signedData));

  util::Bytes inner = type.getEncoding();
  util::append(inner, indefinite(der::contextTag(0, true),
                                 indefinite(der::TagSequence,
                                            signedData.getContent())));
  const util::Bytes ber = indefinite(der::TagSequence, inner);

  cms::SignedData data;
  REQUIRE(cms::verify(ber, content, data, error));
  CHECK_EQ(data.signingTime, 1700000000);
  CHECK_EQ(data.chain.size(), 3u);
}
