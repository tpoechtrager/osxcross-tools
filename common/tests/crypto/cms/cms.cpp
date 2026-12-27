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

#include "common/crypto/cms/cms.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>

#include "common/crypto/crypto.h"
#include "common/crypto/der/der.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/timestamps.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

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
  for (const char *keyType : {"rsa:2048", "ec:P-256", "ec:P-384"}) {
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

    if (keyType[0] == 'r' || harness::hasCMSWithECKeys()) {
      const ut::RunResult result = harness::runOpenSSL(
          {"cms", "-verify", "-binary", "-inform", "DER", "-in",
           dir + "sig.der", "-content", dir + "content", "-CAfile",
           pki.rootPEM, "-purpose", "any", "-out", dir + "out"});
      CHECK_CONTAINS(result.err, "Verification successful");
    }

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
    CHECK(data.hasCDHashes);
    CHECK(data.hasCDHashes2);
    std::vector<cms::CodeDirectoryHash> hashes = hashesOf(content);
    CHECK(cms::checkCDHashes(data, hashes));
    std::swap(hashes[0], hashes[1]);
    CHECK(cms::checkCDHashes(data, hashes));

    // Each attribute alone, and without a CodeDirectory or with another
    // hash behind the first 20 bytes.
    cms::SignedData list = data, pairs = data, none = data;
    list.hasCDHashes2 = pairs.hasCDHashes = false;
    none.hasCDHashes = none.hasCDHashes2 = false;
    hashes[0].hash.back() ^= 1;
    CHECK(cms::checkCDHashes(list, hashes));
    CHECK(!cms::checkCDHashes(pairs, hashes));
    CHECK(cms::checkCDHashes(none, hashes));
    hashes.pop_back();
    CHECK(!cms::checkCDHashes(list, hashes));
    CHECK(!cms::checkCDHashes(pairs, hashes));

    CHECK(!cms::verify(der, util::toBytes("other"), data, error));
    CHECK_EQ(error, "the CMS signature does not match the CodeDirectory");

    util::Bytes changed = der;
    changed[changed.size() - 10] ^= 1;
    CHECK(!cms::verify(changed, content, data, error));
  }
}

TEST("the keys and hash algorithms of a signer") {
  const std::string text = "the CodeDirectory";

  for (const char *keyType : {"rsa:2048", "ec:P-256", "ec:P-384"}) {
    const harness::TestPKI pki = harness::makeTestPKI(keyType, keyType + 3);

    for (const char *digest : {"sha1", "sha256", "sha384", "sha512"}) {
      ut::Context context(std::string(keyType) + " " + digest);

      // LibreSSL signs with SHA-1 for EC keys, whatever -md says.
      if (keyType[0] == 'e' && std::string(digest) != "sha1" &&
          !harness::hasCMSWithECKeys())
        continue;

      const util::Bytes der = util::toBytes(
          harness::runOpenSSL({"cms", "-sign", "-binary", "-md", digest,
                               "-outform", "DER", "-signer", pki.leafPEM,
                               "-inkey", pki.leafKey, "-certfile",
                               pki.intermediatePEM},
                              text)
              .out);
      cms::SignedData data;
      std::string error;
      CHECK(cms::verify(der, util::toBytes(text), data, error));
      CHECK(!cms::verify(der, util::toBytes("other"), data, error));
    }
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

// Replaces the field 'index' of the SignerInfo of a CMS ContentInfo with
// 'value' (an encoded element).
util::Bytes replaceSignerField(const util::Bytes &ber, size_t index,
                               const util::Bytes &value) {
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

  signer.at(index) = value;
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

// Replaces the certificates of a DER-encoded ContentInfo with 'certificates',
// one or more encoded certificates.
util::Bytes replaceCertificates(const util::Bytes &der,
                                const util::Bytes &certificates) {
  der::Reader top(der);
  der::Element contentInfo;
  REQUIRE(top.next(contentInfo));
  const std::vector<der::Element> info = children(contentInfo);
  std::vector<util::Bytes> fields;

  for (const der::Element &field : children(children(info.at(1)).at(0)))
    fields.push_back(field.tag == der::contextTag(0, true)
                         ? der::encode(field.tag, certificates)
                         : field.getEncoding());

  return der::sequence(
      {info.at(0).getEncoding(),
       der::encode(der::contextTag(0, true),
                   {encodeAll(der::TagSequence, fields)})});
}

// The value of the signature of the signer of a CMS ContentInfo.
util::Bytes getSignatureValue(const util::Bytes &ber) {
  util::Bytes data;
  REQUIRE(der::convertBER(ber, data));
  der::Reader top(data);
  der::Element contentInfo;
  REQUIRE(top.next(contentInfo));
  const std::vector<der::Element> wrapper =
      children(children(contentInfo).at(1));
  const std::vector<der::Element> signers =
      children(children(wrapper.at(0)).back());
  util::Bytes value;

  for (const der::Element &field : children(signers.at(0))) {
    if (field.tag == der::TagOctetString)
      value = field.getContent();
  }

  return value;
}

// The time of a token as openssl ts prints it.
int64_t getTokenTime(const std::string &tsa, const util::Bytes &token) {
  REQUIRE(ut::writeFile(tsa + "/print.der", util::toString(token)));
  const std::string text =
      harness::runOpenSSL({"ts", "-reply", "-in", tsa + "/print.der",
                           "-token_in", "-text"})
          .out;
  const size_t at = text.find("Time stamp: ");
  REQUIRE(at != std::string::npos);
  struct tm parts;
  memset(&parts, 0, sizeof(parts));
  REQUIRE(strptime(text.c_str() + at + 12, "%b %d %H:%M:%S %Y", &parts));
  return static_cast<int64_t>(timegm(&parts));
}

util::Bytes makeAttribute(const char *oid, const util::Bytes &value) {
  return der::sequence({der::oid(oid), der::encode(der::TagSet, value)});
}

const char *const OIDTimestampToken = "1.2.840.113549.1.9.16.2.14";

} // unnamed namespace

TEST("time-stamp tokens of openssl ts") {
  const std::string tsa = harness::makeTestTSA();
  const util::Bytes signature = util::toBytes("the signature value");
  std::string error;

  for (const char *digest : {"sha256", "sha1"}) {
    ut::Context context(digest);
    std::string nonceText;
    const util::Bytes token = harness::makeTimestampToken(
        tsa, signature, digest, /*certificates=*/true, &nonceText);
    util::Bytes nonce;
    REQUIRE(util::fromHex(nonceText.size() % 2 ? "0" + nonceText
                                               : nonceText,
                          nonce));

    while (!nonce.empty() && nonce.front() == 0)
      nonce.erase(nonce.begin());

    cms::TimestampToken result;
    CHECK_EQ(cms::verifyTimestampToken(token, signature, util::Bytes(),
                                       result, error),
             cms::TIMESTAMP_VALID);
    CHECK_EQ(result.time, getTokenTime(tsa, token));
    REQUIRE(result.chain.size() == 1u);
    CHECK_EQ(result.chain[0].commonName, "Test TSA");
    CHECK_EQ(cms::verifyTimestampToken(token, signature, nonce, result,
                                       error),
             cms::TIMESTAMP_VALID);

    // The nonce of a request may start with zero bytes, which the token does
    // not have (1 in 256 random nonces).
    util::Bytes padded(3, 0);
    padded.insert(padded.end(), nonce.begin(), nonce.end());
    CHECK_EQ(cms::verifyTimestampToken(token, signature, padded, result,
                                       error),
             cms::TIMESTAMP_VALID);

    util::Bytes otherNonce = nonce;
    otherNonce.back() ^= 1;
    CHECK_EQ(cms::verifyTimestampToken(token, signature, otherNonce, result,
                                       error),
             cms::TIMESTAMP_WRONG_NONCE);
    CHECK_EQ(cms::verifyTimestampToken(token, util::toBytes("other"),
                                       util::Bytes(), result, error),
             cms::TIMESTAMP_WRONG_IMPRINT);

    util::Bytes changed = token;
    changed.back() ^= 1;
    CHECK_EQ(cms::verifyTimestampToken(changed, signature, util::Bytes(),
                                       result, error),
             cms::TIMESTAMP_BAD_SIGNATURE);
  }

  cms::TimestampToken result;
  CHECK_EQ(cms::verifyTimestampToken(
               harness::makeTimestampToken(tsa, signature, "sha384"),
               signature, util::Bytes(), result, error),
           cms::TIMESTAMP_BAD_ALGORITHM);
  CHECK_EQ(cms::verifyTimestampToken(
               harness::makeTimestampToken(tsa, signature, "sha256",
                                           /*certificates=*/false),
               signature, util::Bytes(), result, error),
           cms::TIMESTAMP_BAD_SIGNATURE);
  CHECK_EQ(cms::verifyTimestampToken(util::toBytes("token"), signature,
                                     util::Bytes(), result, error),
           cms::TIMESTAMP_MALFORMED);
}

TEST("time-stamp authorities that are not valid") {
  const std::string tsa = harness::makeTestTSA();
  const util::Bytes signature = util::toBytes("the signature value");
  const util::Bytes token = harness::makeTimestampToken(tsa, signature);

  // The certificate of the authority with the same key, name and serial
  // number, but without the extended key usage timeStamping.
  harness::runOpenSSL({"req", "-x509", "-new", "-key", tsa + "/tsa.key",
                       "-subj", "/CN=Test TSA/O=Test", "-set_serial", "5",
                       "-days", "1", "-addext",
                       "basicConstraints=critical,CA:FALSE", "-outform",
                       "DER", "-out", tsa + "/other.der"});
  std::string other;
  REQUIRE(ut::readFile(tsa + "/other.der", other));
  const util::Bytes withoutUsage =
      replaceCertificates(token, util::toBytes(other));
  cms::TimestampToken result;
  std::string error;
  CHECK_EQ(cms::verifyTimestampToken(withoutUsage, signature, util::Bytes(),
                                     result, error),
           cms::TIMESTAMP_UNTRUSTED);

  // An authority whose issuer may not issue certificates.
  const std::string ca = "basicConstraints=critical,CA:TRUE\n";
  harness::makeCertificate("root", "", ca);
  const std::string good = harness::makeAppleTSA("good", "root");
  REQUIRE(cms::verifyTimestampToken(
              harness::makeTimestampToken(good, signature), signature,
              util::Bytes(), result, error) == cms::TIMESTAMP_VALID);
  CHECK_EQ(result.chain.size(), 2u);
  const std::string bad = harness::makeAppleTSA("bad", "root");
  harness::runOpenSSL({"x509", "-req", "-in", ut::tmpDir() + "/badca.csr",
                       "-CA", ut::tmpDir() + "/root.pem", "-CAkey",
                       ut::tmpDir() + "/root.key", "-set_serial", "7",
                       "-out", ut::tmpDir() + "/badca.pem"});
  CHECK_EQ(cms::verifyTimestampToken(
               harness::makeTimestampToken(bad, signature), signature,
               util::Bytes(), result, error),
           cms::TIMESTAMP_UNTRUSTED);
  CHECK_EQ(error, "\"Test badca\" is not a certification authority");

  // A certificate that expired before the time of the token. openssl
  // knows -not_before from 3.4 on.
  if (!harness::isOpenSSL3() ||
      harness::runOpenSSL({"req", "-help"}).err.find("-not_before") ==
          std::string::npos)
    SKIP("openssl req has no -not_before");

  const std::string expired = harness::makeTestTSA(
      "expired", {"20200101000000Z", "20210101000000Z"});
  CHECK_EQ(cms::verifyTimestampToken(
               harness::makeTimestampToken(expired, signature), signature,
               util::Bytes(), result, error),
           cms::TIMESTAMP_BAD_TIME);
}

TEST("a time-stamp token with many certificates") {
  harness::requireOpenSSL();
  const std::string tsa = harness::makeTestTSA();
  const util::Bytes signature = util::toBytes("the signature value");
  const std::string d = ut::tmpDir() + "/";
  const std::string ca = "basicConstraints=critical,CA:TRUE\n";
  // Two authorities that issued each other.
  harness::makeCertificate("a", "", ca);
  const std::string b = harness::makeCertificate("b", "a", ca);
  const std::string a = harness::makeCertificate("a", "b", ca);
  std::string certificates =
      harness::runOpenSSL({"x509", "-in", tsa + "/tsa.pem", "-outform", "DER"})
          .out;

  // Checking each of them with the key of each possible issuer would take
  // longer than a test may run.
  for (int i = 0; i < 4000; ++i)
    certificates += a + b;

  cms::TimestampToken result;
  std::string error;
  CHECK_EQ(cms::verifyTimestampToken(
               replaceCertificates(
                   harness::makeTimestampToken(tsa, signature),
                   util::toBytes(certificates)),
               signature, util::Bytes(), result, error),
           cms::TIMESTAMP_VALID);
  CHECK_EQ(result.chain.size(), 1u);
}

TEST("a signing time of 0 is a signing time") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const util::Bytes content = util::toBytes("code directory");
  util::Bytes der;
  std::string error;
  REQUIRE(cms::sign(readIdentity(pki), content, hashesOf(content), 0, der,
                    error));

  cms::SignedData data;
  CHECK(!data.hasSigningTime);
  REQUIRE(cms::parse(der, data, error));
  CHECK(data.hasSigningTime);
  CHECK_EQ(data.signingTime, 0);
}

TEST("CMS signatures with a time-stamp token") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string tsa = harness::makeTestTSA();
  const util::Bytes content = util::toBytes("code directory");
  util::Bytes ber;
  std::string error;
  REQUIRE(cms::sign(readIdentity(pki), content, hashesOf(content),
                    1700000000, ber, error));
  const util::Bytes token =
      harness::makeTimestampToken(tsa, getSignatureValue(ber));
  const util::Bytes stamped =
      addUnsignedAttribute(ber, makeAttribute(OIDTimestampToken, token));

  cms::SignedData data;
  REQUIRE(cms::verify(ber, content, data, error));
  CHECK_EQ(data.timestamp, 0);
  CHECK(data.timestampChain.empty());
  REQUIRE(cms::verify(stamped, content, data, error));
  CHECK_EQ(data.timestamp, getTokenTime(tsa, token));
  // The authority's own certificate, which the test authority puts in the
  // token alone.
  REQUIRE(data.timestampChain.size() == 1);
  CHECK_EQ(data.timestampChain[0].commonName, "Test TSA");
  CHECK_EQ(data.signingTime, 1700000000);
  REQUIRE(cms::parse(stamped, data, error));
  CHECK_EQ(data.timestamp, getTokenTime(tsa, token));

  // A token of another signature.
  const util::Bytes otherToken =
      harness::makeTimestampToken(tsa, util::toBytes("other"));
  CHECK(!cms::verify(
      addUnsignedAttribute(ber, makeAttribute(OIDTimestampToken, otherToken)),
      content, data, error));
  CHECK_EQ(error, "invalid time-stamp token: the time-stamp token is not for "
                  "this signature");

  // Apple's codesign rejects every other unsigned attribute.
  CHECK(!cms::verify(
      addUnsignedAttribute(ber, makeAttribute("1.2.3.4", token)), content,
      data, error));
  CHECK_EQ(error, "unknown unsigned attribute in the CMS signature");
}

TEST("signing with a time-stamp token") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string tsa = harness::makeTestTSA();
  const util::Bytes content = util::toBytes("code directory");
  util::Bytes plain, stamped, token;
  std::string error;
  REQUIRE(cms::sign(readIdentity(pki), content, hashesOf(content),
                    1700000000, plain, error));
  REQUIRE(cms::sign(readIdentity(pki), content, hashesOf(content),
                    1700000000, stamped, error,
                    [&](const util::Bytes &signature, util::Bytes &result,
                        std::string &) {
                      result = token = harness::makeTimestampToken(
                          tsa, signature);
                      return true;
                    }));

  // RSA signatures of PKCS#1 v1.5 are deterministic, so the signature
  // without the token is the same.
  util::Bytes der;
  REQUIRE(der::convertBER(stamped, der));
  CHECK(der == addUnsignedAttribute(plain, makeAttribute(OIDTimestampToken,
                                                         token)));

  cms::SignedData data;
  REQUIRE(cms::verify(stamped, content, data, error));
  CHECK_EQ(data.timestamp, getTokenTime(tsa, token));

  CHECK(!cms::sign(readIdentity(pki), content, hashesOf(content), 1700000000,
                   stamped, error,
                   [](const util::Bytes &, util::Bytes &,
                      std::string &message) {
                     message = "no time-stamp";
                     return false;
                   }));
  CHECK_EQ(error, "no time-stamp");
}

TEST("time-stamp requests and responses") {
  const std::string tsa = harness::makeTestTSA();
  const util::Bytes signature = util::toBytes("the signature value");

  // The nonce is an unsigned number; one with the high bit set gets a
  // leading zero byte, as in the requests of Apple's codesign.
  for (const char *nonceText : {"9f07b93c5ed29d67", "0102030405060708"}) {
    ut::Context context(nonceText);
    util::Bytes nonce;
    REQUIRE(util::fromHex(nonceText, nonce));
    const util::Bytes request = cms::makeTimestampRequest(signature, nonce);
    const std::string query = ut::tmpDir() + "/query.tsq";
    REQUIRE(ut::writeFile(query, util::toString(request)));

    const std::string text =
        harness::runOpenSSL({"ts", "-query", "-in", query, "-text"}).out;
    CHECK_CONTAINS(text, "Version: 1\n");
    CHECK_CONTAINS(text, "Hash Algorithm: sha256\n");
    CHECK_CONTAINS(text, "Certificate required: yes\n");
    std::string upper = nonceText;

    for (char &c : upper)
      c = static_cast<char>(toupper(static_cast<unsigned char>(c)));

    CHECK_CONTAINS(text, "Nonce: 0x" + upper + "\n");
    // The policy 1.2.3.4.5.6 after the message imprint.
    const util::Bytes policy = {0x06, 0x05, 0x2a, 0x03, 0x04, 0x05, 0x06};
    CHECK(std::search(request.begin(), request.end(), policy.begin(),
                      policy.end()) == request.begin() + 2 + 3 + 51);
    const util::Bytes imprint = crypto::hash(crypto::SHA256, signature);
    CHECK(std::search(request.begin(), request.end(), imprint.begin(),
                      imprint.end()) != request.end());

    harness::runOpenSSL({"ts", "-reply", "-queryfile", query, "-config",
                         tsa + "/tsa.cnf", "-out", tsa + "/reply.tsr"});
    std::string reply;
    REQUIRE(ut::readFile(tsa + "/reply.tsr", reply));
    int64_t status = -1;
    util::Bytes token;
    REQUIRE(cms::parseTimestampResponse(util::toBytes(reply), status, token));
    CHECK_EQ(status, 0);

    while (!nonce.empty() && nonce.front() == 0)
      nonce.erase(nonce.begin());

    cms::TimestampToken result;
    std::string error;
    CHECK_EQ(cms::verifyTimestampToken(token, signature, nonce, result,
                                       error),
             cms::TIMESTAMP_VALID);
  }

  // TimeStampResp with the status rejection and no token.
  int64_t status = -1;
  util::Bytes token = {1};
  CHECK(cms::parseTimestampResponse({0x30, 0x05, 0x30, 0x03, 0x02, 0x01, 0x02},
                                    status, token));
  CHECK_EQ(status, 2);
  CHECK(token.empty());

  for (const util::Bytes &bad :
       {util::Bytes(), util::toBytes("<html>"), util::Bytes{0x30, 0x00},
        util::Bytes{0x30, 0x05, 0x30, 0x03, 0x02, 0x01, 0x00, 0x00},
        util::Bytes{0x30, 0x07, 0x30, 0x03, 0x02, 0x01, 0x00, 0x02, 0x00}}) {
    CHECK(!cms::parseTimestampResponse(bad, status, token));
  }
}

TEST("signers identified by their subject key identifier") {
  harness::requireOpenSSL();
  harness::makeCertificate("root", "",
                           "basicConstraints=critical,CA:TRUE\n"
                           "keyUsage=critical,keyCertSign\n");
  const std::string leafDER = harness::makeCertificate(
      "signer", "root",
      "basicConstraints=critical,CA:FALSE\n"
      "keyUsage=critical,digitalSignature\n"
      "subjectKeyIdentifier=hash\n");
  x509::Certificate leaf;
  std::string error;
  REQUIRE(x509::parseCertificate(util::toBytes(leafDER), leaf, error));
  REQUIRE(leaf.subjectKeyIdentifier.size() == 20);

  const std::string d = ut::tmpDir() + "/";
  const util::Bytes content = util::toBytes("table digest");
  REQUIRE(ut::writeFile(d + "content", "table digest"));
  harness::runOpenSSL({"cms", "-sign", "-binary", "-nosmimecap", "-keyid",
                       "-md", "sha256", "-in", d + "content", "-signer",
                       d + "signer.pem", "-inkey", d + "signer.key",
                       "-certfile", d + "root.pem", "-outform", "DER",
                       "-out", d + "keyid.der"});
  std::string text;
  REQUIRE(ut::readFile(d + "keyid.der", text));
  const util::Bytes implicit = util::toBytes(text);

  // openssl writes [0] IMPLICIT SubjectKeyIdentifier (RFC 5652, 5.3).
  cms::SignedData data;
  REQUIRE(cms::verify(implicit, content, data, error));
  REQUIRE(!data.chain.empty());
  CHECK(data.chain.front().der == leaf.der);

  // Apple's packages wrap the identifier in an OCTET STRING.
  const util::Bytes wrapped = replaceSignerField(
      implicit, 1, der::encode(der::contextTag(0, true),
                            {der::octetString(leaf.subjectKeyIdentifier)}));
  REQUIRE(cms::verify(wrapped, content, data, error));
  CHECK(data.chain.front().der == leaf.der);

  // No certificate with that identifier, and an empty identifier.
  util::Bytes other = leaf.subjectKeyIdentifier;
  other[0] ^= 1;
  CHECK(!cms::verify(replaceSignerField(
                         implicit, 1, der::encode(der::contextTag(0, false),
                                               other)),
                     content, data, error));
  CHECK(!cms::verify(replaceSignerField(
                         implicit, 1, der::encode(der::contextTag(0, false),
                                               util::Bytes())),
                     content, data, error));
  CHECK_EQ(error, "invalid signer in the CMS signature");
}

namespace {

const char *const OIDData = "1.2.840.113549.1.7.1";
const char *const OIDContentType = "1.2.840.113549.1.9.3";
const char *const OIDMessageDigest = "1.2.840.113549.1.9.4";

// Gives the signer of the CMS signature 'direct' of openssl cms -noattr
// these signed attributes, in this order, and a signature of openssl over
// them as a SET OF.
util::Bytes signAttributes(const harness::TestPKI &pki,
                           const util::Bytes &direct,
                           const std::vector<util::Bytes> &attributes) {
  der::Reader top(direct);
  der::Element contentInfo;
  REQUIRE(top.next(contentInfo));
  const std::vector<der::Element> info = children(contentInfo);
  const std::vector<der::Element> signedData =
      children(children(info.at(1)).at(0));
  const std::vector<der::Element> signer =
      children(children(signedData.back()).at(0));
  // The version, the identifier, the digest and the signature algorithm and
  // the signature.
  REQUIRE(signer.size() == 5u);
  const util::Bytes signature = util::toBytes(
      harness::runOpenSSL({"dgst", "-sha256", "-sign", pki.leafKey},
                          util::toString(encodeAll(der::TagSet, attributes)))
          .out);
  std::vector<util::Bytes> fields;

  for (size_t i = 0; i + 1 < signedData.size(); ++i)
    fields.push_back(signedData[i].getEncoding());

  fields.push_back(der::encode(
      der::TagSet,
      {der::sequence({signer[0].getEncoding(), signer[1].getEncoding(),
                      signer[2].getEncoding(),
                      encodeAll(der::contextTag(0, true), attributes),
                      signer[3].getEncoding(),
                      der::octetString(signature)})}));
  return der::sequence(
      {info.at(0).getEncoding(),
       der::encode(der::contextTag(0, true),
                   {encodeAll(der::TagSequence, fields)})});
}

} // unnamed namespace

TEST("a direct CMS signature covers the detached content") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string text = "the CodeDirectory";
  const util::Bytes content = util::toBytes(text);
  std::vector<std::string> command = {
      "cms", "-sign", "-binary", "-outform", "DER", "-signer", pki.leafPEM,
      "-inkey", pki.leafKey, "-certfile", pki.intermediatePEM};

  cms::SignedData data;
  std::string error;
  const util::Bytes attributes =
      util::toBytes(harness::runOpenSSL(command, text).out);
  REQUIRE(cms::verifyDirect(attributes, content, data, error));
  CHECK_EQ(data.chain.size(), 2u);
  CHECK(!cms::verifyDirect(attributes, util::toBytes("other"), data, error));
  CHECK_EQ(error, "the CMS signature does not match the CodeDirectory");

  command.push_back("-noattr");
  const util::Bytes direct =
      util::toBytes(harness::runOpenSSL(command, text).out);
  REQUIRE(cms::verifyDirect(direct, content, data, error));
  REQUIRE(data.chain.size() == 2u);
  CHECK_EQ(data.chain.front().commonName,
           "Developer ID Application: Test (TEAM123456)");
  CHECK(!cms::verifyDirect(direct, util::toBytes("other"), data, error));
  REQUIRE(cms::verify(direct, content, data, error));
  CHECK(!data.hasSignedAttributes);
  CHECK(!data.strict);
  CHECK(!cms::verify(direct, util::toBytes("other"), data, error));

  command.push_back("-nodetach");
  const util::Bytes attached =
      util::toBytes(harness::runOpenSSL(command, text).out);
  CHECK(!cms::verifyDirect(attached, content, data, error));
}

TEST("the signed attributes of a direct CMS signature") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string text = "the CodeDirectory";
  const util::Bytes content = util::toBytes(text);
  const util::Bytes direct = util::toBytes(
      harness::runOpenSSL({"cms", "-sign", "-binary", "-noattr", "-md",
                           "sha256", "-outform", "DER", "-signer",
                           pki.leafPEM, "-inkey", pki.leafKey, "-certfile",
                           pki.intermediatePEM},
                          text)
          .out);
  const auto digestOf = [](const std::string &data) {
    return der::octetString(util::toBytes(
        harness::runOpenSSL({"dgst", "-sha256", "-binary"}, data).out));
  };
  const util::Bytes value = digestOf(text), otherValue = digestOf("other");
  const util::Bytes type = makeAttribute(OIDContentType, der::oid(OIDData));
  const util::Bytes digest = makeAttribute(OIDMessageDigest, value);
  const util::Bytes otherDigest = makeAttribute(OIDMessageDigest, otherValue);
  // Neither the attributes nor the values of this one are in DER order, as
  // in the signatures of Xcode 7.2.1 and 7.3: the signature covers the bytes
  // as they are.
  const util::Bytes unsorted = der::sequence(
      {der::oid("1.2.840.113635.100.9.2"),
       der::encode(der::TagSet, {der::octetString({2}),
                                 der::octetString({1})})});
  cms::SignedData data;
  std::string error;
  const util::Bytes good =
      signAttributes(pki, direct, {unsorted, digest, type});
  REQUIRE(cms::verify(good, content, data, error));
  CHECK(data.strict);
  REQUIRE(cms::verifyDirect(good, content, data, error));
  CHECK_EQ(data.chain.front().commonName,
           "Developer ID Application: Test (TEAM123456)");

  struct Case {
    const char *name;
    std::vector<util::Bytes> attributes;
    const char *error;
  };

  const char *const badType = "content type in the signed attributes";
  const char *const badDigest = "message digest in the signed attributes";
  const char *const mismatch = "does not match the CodeDirectory";

  // Each has a valid signature over its attributes.
  for (const Case &entry : std::vector<Case>{
           {"no attributes", {}, badType},
           {"no message digest", {type}, badDigest},
           {"another message digest", {type, otherDigest}, mismatch},
           {"message digest twice", {type, digest, digest}, badDigest},
           {"another message digest first", {type, otherDigest, digest},
            badDigest},
           {"another message digest last", {type, digest, otherDigest},
            badDigest},
           {"two values of the message digest",
            {type, der::sequence({der::oid(OIDMessageDigest),
                                  der::encode(der::TagSet,
                                              {value, otherValue})})},
            badDigest},
           {"message digest of another type",
            {type, makeAttribute(OIDMessageDigest, der::integer(1))},
            mismatch},
           {"no content type", {digest}, badType},
           {"another content type",
            {makeAttribute(OIDContentType,
                           der::oid("1.2.840.113549.1.9.16.1.4")), digest},
            badType},
           {"content type twice", {type, type, digest}, badType},
           {"two values of the content type",
            {der::sequence({der::oid(OIDContentType),
                            der::encode(der::TagSet, {der::oid(OIDData),
                                                      der::oid(OIDData)})}),
             digest},
            badType},
       }) {
    ut::Context context(entry.name);
    CHECK(!cms::verifyDirect(signAttributes(pki, direct, entry.attributes),
                             content, data, error));
    CHECK_CONTAINS(error, entry.error);

    // cms::verify() takes some of them, but tells.
    if (cms::verify(signAttributes(pki, direct, entry.attributes), content,
                    data, error))
      CHECK(!data.strict);
  }

  REQUIRE(cms::verify(signAttributes(pki, direct, {type, digest, digest}),
                      content, data, error));
  CHECK(!data.strict);

  // The attributes were changed after signing: the last value of 'unsorted'.
  util::Bytes changed = good;
  const util::Bytes last = {0x04, 0x01, 0x01};
  const auto at = std::search(changed.begin(), changed.end(), unsorted.begin(),
                              unsorted.end());
  REQUIRE(at != changed.end());
  REQUIRE(std::equal(last.begin(), last.end(), at + unsorted.size() - 3));
  *(at + unsorted.size() - 1) = 3;
  CHECK(!cms::verifyDirect(changed, content, data, error));
  CHECK_EQ(error, "the CMS signature is not valid");

  // The signature is not the signer's.
  changed = good;
  changed.back() ^= 1;
  CHECK(!cms::verifyDirect(changed, content, data, error));
  CHECK_EQ(error, "the CMS signature is not valid");

  CHECK(!cms::verifyDirect(addUnsignedAttribute(good, type), content, data,
                           error));
  CHECK_CONTAINS(error, "without unsigned attributes");
  CHECK(!cms::verifyDirect(
      addUnsignedAttribute(good, makeAttribute(OIDTimestampToken, type)),
      content, data, error));
  CHECK_CONTAINS(error, "without unsigned attributes");
}

TEST("the detached SignedData of a package") {
  const harness::TestPKI pki = harness::makeTestPKI("rsa:2048", "package");
  const x509::Identity identity = readIdentity(pki);
  // The content is the SHA-1 of the compressed table of contents.
  const util::Bytes content = crypto::hash(crypto::SHA1,
                                           util::toBytes("a table"));
  util::Bytes der;
  std::string error;
  REQUIRE(cms::signPackage(identity, content, 1700000000, der, error));

  const std::string dir = pki.dir + "/";
  REQUIRE(ut::writeFile(dir + "package.der", util::toString(der)));
  REQUIRE(ut::writeFile(dir + "package.content", util::toString(content)));
  const ut::RunResult result = harness::runOpenSSL(
      {"cms", "-verify", "-binary", "-inform", "DER", "-in",
       dir + "package.der", "-content", dir + "package.content", "-CAfile",
       pki.rootPEM, "-purpose", "any", "-out", dir + "package.out"});
  CHECK_CONTAINS(result.err, "Verification successful");

  const std::string text =
      harness::runOpenSSL({"asn1parse", "-inform", "DER", "-in",
                           dir + "package.der"})
          .out;
  CHECK_CONTAINS(text, ":sha1WithRSAEncryption");
  CHECK_CONTAINS(text, ":sha1");
  CHECK_CONTAINS(text, "UTCTIME           :231114221320Z");
  CHECK(text.find("1.2.840.113635.100.9") == std::string::npos);

  // The outer elements have indefinite lengths, as productsign writes
  // them.
  CHECK_EQ(der[1], 0x80);

  // The signed attributes are the content type, the signing time and the
  // message digest, in the order of their encodings.
  const size_t type = text.find(":contentType");
  const size_t time = text.find(":signingTime");
  const size_t digest = text.find(":messageDigest");
  REQUIRE(type != std::string::npos);
  CHECK(type < time && time < digest);

  cms::SignedData data;
  REQUIRE(cms::verify(der, content, data, error));
  CHECK_EQ(data.signingTime, 1700000000);
  REQUIRE(data.chain.size() == 3u);
  CHECK(data.cdHashes.empty());
  CHECK(!cms::verify(der, util::toBytes("other"), data, error));
}

TEST("a package signature with a time-stamp token and with an EC key") {
  const std::string tsa = harness::makeTestTSA();
  const harness::TestPKI pki = harness::makeTestPKI("rsa:2048", "package-ts");
  const x509::Identity identity = readIdentity(pki);
  const util::Bytes content = crypto::hash(crypto::SHA1, util::toBytes("t"));
  util::Bytes der, signature;
  std::string error;
  REQUIRE(cms::signPackage(
      identity, content, 1700000000, der, error,
      [&](const util::Bytes &value, util::Bytes &token, std::string &) {
        signature = value;
        token = harness::makeTimestampToken(tsa, value, "sha1");
        return true;
      }));
  CHECK(getSignatureValue(der) == signature);
  cms::SignedData data;
  REQUIRE(cms::verify(der, content, data, error));
  CHECK(data.timestamp != 0);

  const harness::TestPKI ec = harness::makeTestPKI("ec:P-256", "package-ec");
  CHECK(!cms::signPackage(readIdentity(ec), content, 0, der, error));
  CHECK_EQ(error, "package signatures need an RSA key");
  CHECK(!cms::signPackage(x509::Identity(), content, 0, der, error));
  CHECK_EQ(error, "the identity has no certificate");
}

TEST("two certification authorities with the same name") {
  harness::requireOpenSSL();
  const std::string d = ut::tmpDir() + "/";
  const std::string ca = "basicConstraints=critical,CA:TRUE\n";
  const auto parse = [](const std::string &der) {
    x509::Certificate certificate;
    std::string error;
    REQUIRE(x509::parseCertificate(util::toBytes(der), certificate, error));
    return certificate;
  };
  const x509::Certificate root = parse(harness::makeCertificate("root", "",
                                                                ca));
  const x509::Certificate first = parse(harness::makeCertificate("ca", "root",
                                                                 ca));
  const x509::Certificate leaf1 = parse(harness::makeCertificate("leaf1",
                                                                 "ca", ca));
  // The CA with another key.
  const x509::Certificate second = parse(harness::makeCertificate("ca", "root",
                                                                  ca));
  const x509::Certificate leaf2 = parse(harness::makeCertificate("leaf2",
                                                                 "ca", ca));
  REQUIRE(first.subjectName == second.subjectName);

  const std::vector<x509::Certificate> both = {first, second},
                                       reversed = {second, first};
  CHECK(x509::findIssuer(leaf1, both)->der == first.der);
  CHECK(x509::findIssuer(leaf1, reversed)->der == first.der);
  CHECK(x509::findIssuer(leaf2, both)->der == second.der);
  CHECK(x509::findIssuer(leaf2, reversed)->der == second.der);
  CHECK(x509::findIssuer(root, both) == nullptr);

  // Only the last 16 certificates of the name are checked.
  std::vector<x509::Certificate> many(16, second);
  many.insert(many.begin(), first);
  CHECK(x509::findIssuer(leaf1, many)->der == second.der);
  many.erase(many.end() - 1);
  CHECK(x509::findIssuer(leaf1, many)->der == first.der);

  // The certificates are a SET OF in the order of their DER encoding, so
  // one of the two leaves comes with its issuer first.
  for (const x509::Certificate &leaf : {leaf1, leaf2}) {
    ut::Context context(leaf.commonName);
    std::string pem, error;
    REQUIRE(ut::readFile(d + leaf.commonName.substr(5) + ".key", pem));
    x509::KeyFile contents;
    REQUIRE(x509::readKeyFile(util::toBytes(pem), "", contents, error) ==
            x509::PKCS12_OK);
    // The identity of the key with its issuer, in both orders of the CAs.
    for (const std::vector<x509::Certificate> &cas : {both, reversed}) {
      contents.certificates = cas;
      contents.certificates.push_back(leaf);
      contents.certificates.push_back(root);
      const std::vector<x509::Identity> identities =
          x509::buildIdentities(contents);
      REQUIRE(identities.size() == 1u);
      REQUIRE(identities[0].chain.size() == 3u);
      CHECK(identities[0].chain[1].der ==
            (leaf.der == leaf1.der ? first : second).der);
    }

    x509::Identity identity;
    identity.key = contents.keys.at(0);
    identity.chain = {leaf, first, second, root};
    const util::Bytes content = util::toBytes("content");
    util::Bytes der;
    cms::SignedData data;
    REQUIRE(cms::sign(identity, content, hashesOf(content), 0, der, error));
    CHECK(cms::verify(der, content, data, error));
    REQUIRE(data.chain.size() == 3u);
    CHECK(data.chain[1].der == (leaf.der == leaf1.der ? first : second).der);
  }
}

namespace {

// A time-stamp authority with a key of 'keyType' and its self-signed
// certificate, <ut::tmpDir()>/<name>.key and .pem.
void makeAuthority(const std::string &name, const std::string &keyType) {
  const std::string d = ut::tmpDir() + "/";
  harness::generateKey(keyType, name + ".key");
  harness::runOpenSSL({"req", "-x509", "-new", "-key", d + name + ".key",
                       "-subj", "/CN=Test TSA/O=Test", "-days", "1",
                       "-addext", "basicConstraints=critical,CA:FALSE",
                       "-addext", "extendedKeyUsage=critical,timeStamping",
                       "-out", d + name + ".pem"});
}

// The current time as a GeneralizedTime, within the validity of a
// certificate of makeAuthority().
std::string now() {
  const util::Bytes time = der::time(::time(nullptr));
  return "20" + std::string(time.begin() + 2, time.end());
}

// A TSTInfo for the SHA-256 of 'signature', followed by 'optional' fields.
util::Bytes makeTSTInfo(const util::Bytes &signature,
                        const std::string &genTime = now(),
                        int version = 1,
                        const util::Bytes &optional = util::Bytes()) {
  util::Bytes fields = der::integer(version);
  util::append(fields, der::oid("1.2.3.4.5.6"));
  util::append(
      fields,
      der::sequence(
          {der::sequence({der::oid("2.16.840.1.101.3.4.2.1"), der::null()}),
           der::octetString(crypto::hash(crypto::SHA256, signature))}));
  util::append(fields, der::integer(7));
  util::append(fields, der::encode(der::TagGeneralizedTime,
                                   util::toBytes(genTime)));
  util::append(fields, optional);
  return der::encode(der::TagSequence, fields);
}

// The token of the authority <name> over 'tstInfo', from openssl cms.
util::Bytes signToken(const std::string &name, const util::Bytes &tstInfo,
                      const std::string &digest = "sha256",
                      const std::vector<std::string> &options =
                          std::vector<std::string>()) {
  const std::string d = ut::tmpDir() + "/";
  REQUIRE(ut::writeFile(d + "tstinfo", util::toString(tstInfo)));
  std::vector<std::string> command = {
      "cms",       "-sign",       "-binary",
      "-nodetach", "-outform",    "DER",
      "-md",       digest,        "-econtent_type",
      "1.2.840.113549.1.9.16.1.4", "-signer",
      d + name + ".pem",           "-inkey",
      d + name + ".key",           "-in",
      d + "tstinfo",               "-out",
      d + "token.der"};
  command.insert(command.end(), options.begin(), options.end());
  harness::runOpenSSL(command);
  std::string token;
  REQUIRE(ut::readFile(d + "token.der", token));
  return util::toBytes(token);
}

// The token with its content in a constructed OCTET STRING of two parts.
util::Bytes splitContent(const util::Bytes &token) {
  util::Bytes data;
  REQUIRE(der::convertBER(token, data));
  der::Reader top(data);
  der::Element contentInfo;
  REQUIRE(top.next(contentInfo));
  const std::vector<der::Element> info = children(contentInfo);
  const std::vector<der::Element> signedData =
      children(children(info.at(1)).at(0));
  const std::vector<der::Element> encapsulated = children(signedData.at(2));
  const util::Bytes content =
      children(encapsulated.at(1)).at(0).getContent();
  const util::Bytes first(content.begin(), content.begin() + 10),
      second(content.begin() + 10, content.end());
  std::vector<util::Bytes> fields;

  for (const der::Element &field : signedData)
    fields.push_back(field.getEncoding());

  fields[2] = der::sequence(
      {encapsulated.at(0).getEncoding(),
       der::encode(der::contextTag(0, true),
                   {der::encode(der::TagOctetString | der::Constructed,
                                {der::octetString(first),
                                 der::octetString(second)})})});
  return der::sequence(
      {info.at(0).getEncoding(),
       der::encode(der::contextTag(0, true),
                   {encodeAll(der::TagSequence, fields)})});
}

cms::TimestampStatus verifyToken(const util::Bytes &token,
                                 const util::Bytes &signature,
                                 std::string &error) {
  cms::TimestampToken result;
  return cms::verifyTimestampToken(token, signature, util::Bytes(), result,
                                   error);
}

} // unnamed namespace

TEST("time-stamp tokens of authorities with other algorithms") {
  harness::requireOpenSSL();
  const util::Bytes signature = util::toBytes("the signature value");
  std::string error;
  makeAuthority("p384", "ec:P-384");
  makeAuthority("rsa", "rsa:2048");

  for (const char *name : {"p384", "rsa"}) {
    // LibreSSL signs with SHA-1 for EC keys, whatever -md says.
    if (name[0] == 'p' && !harness::hasCMSWithECKeys())
      continue;

    for (const char *digest : {"sha384", "sha512"}) {
      ut::Context context(std::string(name) + " " + digest);
      CHECK_EQ(verifyToken(signToken(name, makeTSTInfo(signature), digest),
                           signature, error),
               cms::TIMESTAMP_VALID);
    }
  }

  CHECK_EQ(verifyToken(signToken("rsa", makeTSTInfo(signature), "sha224"),
                       signature, error),
           cms::TIMESTAMP_BAD_ALGORITHM);
  CHECK_EQ(error, "unsupported digest algorithm of the time-stamp authority");
}

TEST("content of CMS signatures in parts") {
  harness::requireOpenSSL();
  const util::Bytes signature = util::toBytes("the signature value");
  std::string error;
  makeAuthority("tsa", "rsa:2048");
  // After the authority, so that its time is within the validity.
  const util::Bytes tstInfo = makeTSTInfo(signature);
  CHECK_EQ(verifyToken(splitContent(signToken("tsa", tstInfo)), signature,
                       error),
           cms::TIMESTAMP_VALID);
  // openssl writes a constructed string with indefinite lengths.
  CHECK_EQ(verifyToken(signToken("tsa", tstInfo, "sha256", {"-stream"}),
                       signature, error),
           cms::TIMESTAMP_VALID);
}

TEST("the signature algorithm of the signer") {
  const std::string text = "the CodeDirectory";
  const util::Bytes content = util::toBytes(text);
  const char *const unsupported = "unsupported signature algorithm ";

  for (const char *keyType : {"rsa:2048", "ec:P-256"}) {
    const harness::TestPKI pki = harness::makeTestPKI(keyType, keyType + 3);
    const bool rsa = keyType[0] == 'r';
    // LibreSSL signs with SHA-1 for EC keys, whatever -md says.
    const char *const digest =
        rsa || harness::hasCMSWithECKeys() ? "sha256" : "sha1";
    const util::Bytes der = util::toBytes(
        harness::runOpenSSL({"cms", "-sign", "-binary", "-md", digest,
                             "-outform", "DER", "-signer", pki.leafPEM,
                             "-inkey", pki.leafKey, "-certfile",
                             pki.intermediatePEM},
                            text)
            .out);
    const auto verifyWith = [&](const char *oid, std::string &error) {
      cms::SignedData data;
      // The fifth field, after the signed attributes.
      return cms::verify(
          replaceSignerField(der, 4, der::sequence({der::oid(oid)})), content,
          data, error);
    };

    // RSASSA-PSS, ECDSA for RSA keys and RSA for EC keys, and 1.2.3.
    for (const char *oid :
         {"1.2.840.113549.1.1.10",
          rsa ? "1.2.840.10045.4.3.2" : "1.2.840.113549.1.1.1", "1.2.3"}) {
      ut::Context context(std::string(keyType) + " " + oid);
      std::string error;
      CHECK(!verifyWith(oid, error));
      CHECK_CONTAINS(error, unsupported);
    }

    // The hash of the algorithm is not used.
    for (const char *oid :
         {rsa ? "1.2.840.113549.1.1.1" : "1.2.840.10045.2.1",
          rsa ? "1.2.840.113549.1.1.5" : "1.2.840.10045.4.1",
          rsa ? "1.2.840.113549.1.1.13" : "1.2.840.10045.4.3.4"}) {
      ut::Context context(std::string(keyType) + " " + oid);
      std::string error;
      CHECK(verifyWith(oid, error));
    }
  }
}

TEST("the fields of time-stamp tokens") {
  harness::requireOpenSSL();
  const util::Bytes signature = util::toBytes("the signature value");
  std::string error;
  makeAuthority("tsa", "rsa:2048");
  const auto check = [&](const util::Bytes &tstInfo) {
    return verifyToken(signToken("tsa", tstInfo), signature, error);
  };
  const std::string time = now().substr(0, 14);
  const util::Bytes extensionValue = der::octetString({5, 0});
  const util::Bytes extension =
      der::sequence({der::oid("1.2.3.4"), extensionValue});
  const util::Bytes critical = der::sequence(
      {der::oid("1.2.3.4"), der::boolean(true), extensionValue});
  const util::Bytes tsa =
      der::encode(der::contextTag(0, true),
                  {der::encode(der::contextTag(6, false),
                               util::toBytes("http://tsa"))});

  // accuracy, ordering, nonce, tsa and a non-critical extension.
  util::Bytes all = der::sequence({der::integer(1)});
  util::append(all, der::boolean(false));
  util::append(all, der::integer(5));
  util::append(all, tsa);
  util::append(all, der::encode(der::contextTag(1, true), extension));
  CHECK_EQ(check(makeTSTInfo(signature, now(), 1, all)), cms::TIMESTAMP_VALID);
  CHECK_EQ(check(makeTSTInfo(signature, time + ".5Z")), cms::TIMESTAMP_VALID);

  for (const util::Bytes &tstInfo : std::vector<util::Bytes>{
           makeTSTInfo(signature, now(), 9),
           makeTSTInfo(signature, now(), 1,
                       der::encode(der::contextTag(1, true), critical)),
           makeTSTInfo(signature, now(), 1, der::null()),
           makeTSTInfo(signature, time + ".xyzZ"),
           makeTSTInfo(signature, time + ".Z"),
           makeTSTInfo(signature, "20270230000000Z"),
           makeTSTInfo(signature, "20270431000000Z"),
       }) {
    ut::Context context(util::toHex(tstInfo));
    CHECK_EQ(check(tstInfo), cms::TIMESTAMP_MALFORMED);
  }

  // A token without a nonce, for a request with one.
  const util::Bytes token = signToken("tsa", makeTSTInfo(signature));

  for (const util::Bytes &nonce : {util::Bytes{5}, util::Bytes(8, 0)}) {
    cms::TimestampToken result;
    CHECK_EQ(cms::verifyTimestampToken(token, signature, nonce, result, error),
             cms::TIMESTAMP_WRONG_NONCE);
  }

  util::Bytes trailing = makeTSTInfo(signature);
  util::append(trailing, der::null());
  CHECK_EQ(check(trailing), cms::TIMESTAMP_MALFORMED);

  // No signed attributes, and attributes without the content type.
  const util::Bytes tstInfo = makeTSTInfo(signature);
  const util::Bytes direct = signToken("tsa", tstInfo, "sha256", {"-noattr"});
  harness::TestPKI authority;
  authority.leafKey = ut::tmpDir() + "/tsa.key";
  const util::Bytes messageDigest = makeAttribute(
      OIDMessageDigest,
      der::octetString(crypto::hash(crypto::SHA256, tstInfo)));

  for (const util::Bytes &token :
       {direct, signAttributes(authority, direct, {messageDigest})}) {
    CHECK_EQ(verifyToken(token, signature, error),
             cms::TIMESTAMP_BAD_SIGNATURE);
    CHECK_CONTAINS(error, "content type");
  }
}

TEST("signing times that do not fit in a certificate time") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const x509::Identity identity = readIdentity(pki);
  const util::Bytes content = util::toBytes("the CodeDirectory");
  util::Bytes der;
  std::string error;

  // The first second of the years 0 and 10000 is one too early and late.
  for (int64_t time : {INT64_C(-62167219201), INT64_C(253402300800)}) {
    ut::Context context(std::to_string(time));
    CHECK(!cms::sign(identity, content, hashesOf(content), time, der, error));
    CHECK_EQ(error, "the signing time is outside the years 0 to 9999");
    error.clear();
    CHECK(!cms::signPackage(identity, content, time, der, error));
    CHECK_EQ(error, "the signing time is outside the years 0 to 9999");
  }

  // The last second of the year 9999.
  cms::SignedData data;
  REQUIRE(cms::sign(identity, content, hashesOf(content),
                    INT64_C(253402300799), der, error));
  REQUIRE(cms::verify(der, content, data, error));
  CHECK_EQ(data.signingTime, INT64_C(253402300799));
}

TEST("SignedData with its content") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string dir = pki.dir + "/";
  const std::string text = "the content of a provisioning profile\n";
  REQUIRE(ut::writeFile(dir + "content", text));

  // Signs the content with openssl and returns the SignedData.
  const auto sign = [&](const std::vector<std::string> &options) {
    std::vector<std::string> command = {
        "cms",     "-sign",           "-binary",   "-outform",
        "DER",     "-in",             dir + "content", "-signer",
        pki.leafPEM, "-inkey",        pki.leafKey, "-certfile",
        pki.intermediatePEM, "-out",  dir + "signed.der"};
    command.insert(command.end(), options.begin(), options.end());
    harness::runOpenSSL(command);
    std::string data;
    REQUIRE(ut::readFile(dir + "signed.der", data));
    return util::toBytes(data);
  };

  cms::SignedData data;
  util::Bytes content;
  std::string error;

  for (const std::vector<std::string> &options :
       std::vector<std::vector<std::string>>{
           {"-nodetach"},
           {"-nodetach", "-noattr"},
           {"-nodetach", "-md", "sha1"},
           // Indefinite lengths and a constructed string.
           {"-nodetach", "-stream"}}) {
    ut::Context context(options.back());
    REQUIRE(cms::verifyContent(sign(options), data, content, error));
    CHECK_EQ(util::toString(content), text);
    REQUIRE(!data.chain.empty());
    CHECK_EQ(data.chain.front().commonName,
             "Developer ID Application: Test (TEAM123456)");
  }

  content.clear();
  CHECK(!cms::verifyContent(sign({}), data, content, error));
  CHECK_EQ(error, "the CMS signature does not contain data");
  CHECK(!cms::verifyContent(
      sign({"-nodetach", "-econtent_type", "1.2.840.113549.1.7.5"}), data,
      content, error));
  CHECK_EQ(error, "the CMS signature does not contain data");

  const util::Bytes good = sign({"-nodetach"});
  util::Bytes changed = good;
  const std::string needle = "provisioning";
  const auto at = std::search(changed.begin(), changed.end(), needle.begin(),
                              needle.end());
  REQUIRE(at != changed.end());
  *at = 'P';
  CHECK(!cms::verifyContent(changed, data, content, error));
  CHECK_EQ(error, "the CMS signature does not match the content");

  // Other errors keep their reason.
  CHECK(!cms::verifyContent(sign({"-nodetach", "-md", "md5"}), data, content,
                            error));
  CHECK_EQ(error, "unsupported digest algorithm in the CMS signature");

  changed = good;
  changed.back() ^= 1;
  CHECK(!cms::verifyContent(changed, data, content, error));
  changed = good;
  changed.push_back(0);
  CHECK(!cms::verifyContent(changed, data, content, error));
  changed.assign(good.begin(), good.begin() + good.size() / 2);
  CHECK(!cms::verifyContent(changed, data, content, error));
  CHECK(content.empty());

  // A second signer.
  harness::makeLeaf(pki, "other", {"-days", "30"});
  CHECK(!cms::verifyContent(
      sign({"-nodetach", "-signer", dir + "other.pem", "-inkey",
            dir + "other.key"}),
      data, content, error));
  CHECK_EQ(error, "the CMS signature does not have exactly one signer and one "
                  "content");
}
