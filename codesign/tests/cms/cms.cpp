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

#include <ctime>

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

namespace {

std::vector<der::Element> children(const der::Element &element) {
  std::vector<der::Element> result;
  der::Reader reader(element);
  der::Element child;

  while (reader.next(child))
    result.push_back(child);

  return result;
}

util::Bytes encodeAll(uint8_t tag, const std::vector<util::Bytes> &parts) {
  util::Bytes content;

  for (const util::Bytes &part : parts)
    content.insert(content.end(), part.begin(), part.end());

  return der::encode(tag, content);
}

// Adds unsigned attributes ([1]) with one attribute to the signer of a CMS
// ContentInfo, as a time-stamp authority's client does.
util::Bytes addUnsignedAttribute(const util::Bytes &ber,
                                 const util::Bytes &attribute) {
  util::Bytes data;
  REQUIRE(der::convertBER(ber, data));
  der::Reader top(data);
  der::Element contentInfo;
  REQUIRE(top.next(contentInfo));
  const std::vector<der::Element> info = children(contentInfo);
  const std::vector<der::Element> wrapper = children(info.at(1));
  std::vector<der::Element> signedData = children(wrapper.at(0));
  const std::vector<der::Element> signers = children(signedData.back());
  std::vector<util::Bytes> signer;

  for (const der::Element &field : children(signers.at(0)))
    signer.push_back(field.getEncoding());

  signer.push_back(der::encode(der::contextTag(1, true), {attribute}));
  std::vector<util::Bytes> fields;

  for (size_t i = 0; i + 1 < signedData.size(); ++i)
    fields.push_back(signedData[i].getEncoding());

  fields.push_back(
      der::encode(der::TagSet, {encodeAll(der::TagSequence, signer)}));
  return der::sequence(
      {info.at(0).getEncoding(),
       der::encode(der::contextTag(0, true),
                   {encodeAll(der::TagSequence, fields)})});
}

} // unnamed namespace

TEST("the time of a time-stamp token") {
  // The token comes from openssl ts -reply, a time-stamp authority of its
  // own (RFC 3161); its time is the one that openssl prints for it.
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string d = ut::tmpDir() + "/";
  harness::generateKey("rsa:2048", "tsa.key");
  REQUIRE(ut::writeFile(d + "tsa.cnf",
                        "[tsa]\ndefault_tsa = config\n[config]\n"
                        "serial = " + d + "serial\nsigner_cert = " + d +
                            "tsa.pem\nsigner_key = " + d +
                            "tsa.key\nsigner_digest = sha256\n"
                            "default_policy = 1.2.3.4\ndigests = sha256\n"
                            "ess_cert_id_alg = sha256\n"
                            "[ext]\nextendedKeyUsage = critical,"
                            "timeStamping\n"));
  REQUIRE(ut::writeFile(d + "serial", "01\n"));
  harness::runOpenSSL({"req", "-x509", "-new", "-key", "tsa.key", "-subj",
                       "/CN=Test TSA", "-days", "1", "-config", "tsa.cnf",
                       "-extensions", "ext", "-out", "tsa.pem"});
  REQUIRE(ut::writeFile(d + "data", "signature"));
  harness::runOpenSSL({"ts", "-query", "-data", "data", "-sha256", "-cert",
                       "-out", "query.tsq"});
  harness::runOpenSSL({"ts", "-reply", "-queryfile", "query.tsq", "-config",
                       "tsa.cnf", "-token_out", "-out", "token.der"});
  const std::string text =
      harness::runOpenSSL({"ts", "-reply", "-in", "token.der", "-token_in",
                           "-text"})
          .out;
  const size_t at = text.find("Time stamp: ");
  REQUIRE(at != std::string::npos);
  struct tm parts = {};
  REQUIRE(strptime(text.c_str() + at + 12, "%b %d %H:%M:%S %Y", &parts));
  const int64_t expected = static_cast<int64_t>(timegm(&parts));

  std::string token;
  REQUIRE(ut::readFile(d + "token.der", token));
  const util::Bytes attribute =
      der::sequence({der::oid("1.2.840.113549.1.9.16.2.14"),
                     der::encode(der::TagSet, util::toBytes(token))});
  const util::Bytes content = util::toBytes("code directory");
  util::Bytes ber;
  std::string error;
  REQUIRE(cms::sign(readIdentity(pki), content, hashesOf(content),
                    1700000000, ber, error));

  cms::SignedData data;
  REQUIRE(cms::parse(ber, data, error));
  CHECK_EQ(data.timestamp, 0);
  REQUIRE(cms::parse(addUnsignedAttribute(ber, attribute), data, error));
  CHECK_EQ(data.timestamp, expected);
  CHECK_EQ(data.signingTime, 1700000000);
}
