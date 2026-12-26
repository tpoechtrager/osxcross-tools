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

#include "identity/identity.h"

#include "common/tests/harness/certificates.h"
#include "common/tests/harness/macho-fixtures.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/timestamps.h"
#include "common/base/macho/image.h"
#include "common/base/util/text.h"
#include "common/codesign/requirements/requirements.h"
#include "sign/macho.h"
#include "common/codesign/verify/cms.h"
#include "common/codesign/signature/embedded.h"
#include "common/crypto/identity/apple-certificates.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// The signer of the test PKI with another team ID in the CodeDirectory.
class OtherTeamSigner : public identity::CertificateSigner {
public:
  using identity::CertificateSigner::CertificateSigner;
  std::string getTeamID() const override { return "OTHERTEAM1"; }
};

// A chain of certificates made with openssl, the leaf first, each with
// the given organization (none if empty).
std::vector<x509::Certificate> makeChain(
    const std::vector<std::string> &organizations) {
  std::vector<x509::Certificate> chain(organizations.size());

  for (size_t i = organizations.size(); i-- > 0;) {
    const std::string name = "c" + std::to_string(i);
    const std::string subject =
        "/CN=" + name +
        (organizations[i].empty() ? "" : "/O=" + organizations[i]);
    harness::generateKey("ec:P-256", name + ".key");

    if (i + 1 == organizations.size()) {
      harness::runOpenSSL({"req", "-x509", "-new", "-key", name + ".key",
                           "-subj", subject, "-outform", "DER", "-out",
                           name + ".der"});
    } else {
      const std::string issuer = "c" + std::to_string(i + 1);
      harness::runOpenSSL({"req", "-new", "-key", name + ".key", "-subj",
                           subject, "-out", name + ".csr"});
      harness::runOpenSSL({"x509", "-req", "-in", name + ".csr", "-CA",
                           issuer + ".der", "-CAform", "DER",
                           "-CAkey", issuer + ".key",
                           "-set_serial", "2", "-outform", "DER", "-out",
                           name + ".der"});
    }

    std::string der, error;
    REQUIRE(ut::readFile(ut::tmpDir() + "/" + name + ".der", der));
    REQUIRE(x509::parseCertificate(util::toBytes(der), chain[i], error));
  }

  return chain;
}

std::string sha1Of(const x509::Certificate &certificate) {
  return util::toHex(crypto::hash(crypto::SHA1, certificate.der));
}

} // unnamed namespace

TEST("the team ID is only compared for Apple's developer certificates") {
  // Apple's codesign compares it with the organizational unit only for
  // chains under Apple's root; the test PKI has its own.
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity(pki.identityPEM, {},
                                identity::getLookupPolicy(), found, error));
  const OtherTeamSigner signer(found, 0);
  sign::Options options;
  options.signer = &signer;
  util::Bytes data = harness::readMachO("arm64-exe");
  REQUIRE(sign::signMachO(data, "tool", options, error));

  macho::Image image;
  signature::EmbeddedSignature embedded;
  REQUIRE(macho::parseImage(data, image, error));
  REQUIRE(signature::readEmbeddedSignature(data, image, embedded, error));
  CHECK_EQ(embedded.getPrimary().teamID, "OTHERTEAM1");
  std::vector<requirements::Certificate> certificates;
  CHECK_EQ(verify::verifyCMS(embedded, certificates, error),
           verify::VALID);
  CHECK_EQ(certificates.size(), 3u);
}

TEST("no team ID from certificates outside of Apple's PKI") {
  // Apple's codesign on macOS 26 wrote no team ID for a certificate of a
  // test CA with an organizational unit.
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity(pki.identityPEM, {},
                                identity::getLookupPolicy(), found, error));
  REQUIRE(found.chain.front().subject.at("OU") == "TEAM123456");
  CHECK_EQ(identity::CertificateSigner(found, 0).getTeamID(), "");
}

TEST("only Apple's time-stamp authority for code under Apple's root") {
  std::string der, error;
  REQUIRE(util::decodeBase64(harness::AppleRootCA, der));
  x509::Certificate apple;
  REQUIRE(x509::parseCertificate(util::toBytes(der), apple, error));
  x509::Certificate leaf, other;
  leaf.der = {1};
  // The name of Apple's root is not enough.
  other = apple;
  other.der.back() ^= 1;

  CHECK(verify::isAcceptedAuthority({leaf, apple}, {leaf, apple}));
  CHECK(!verify::isAcceptedAuthority({leaf, apple}, {leaf, other}));
  CHECK(!verify::isAcceptedAuthority({leaf, apple}, {leaf}));
  CHECK(!verify::isAcceptedAuthority({leaf, apple}, {apple, leaf}));
  CHECK(verify::isAcceptedAuthority({leaf, other}, {leaf, other}));
  CHECK(verify::isAcceptedAuthority({leaf, other}, {leaf, apple}));
}

TEST("checkCMS() takes only Apple's time-stamp under Apple's root") {
  // A file signed under Apple's root cannot be made here, so the roots of
  // the test PKI and of the authority stand in for it.
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string tsa = harness::makeTestTSA();
  harness::TestTSAServer server(tsa, "reply");
  http::URL url;
  REQUIRE(http::parseURL(server.getURL(), url));
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity(pki.identityPEM, {},
                                identity::getLookupPolicy(), found, error));
  const identity::CertificateSigner signer(found, 0, &url);
  sign::Options options;
  options.signer = &signer;
  util::Bytes data = harness::readMachO("arm64-exe");
  REQUIRE(sign::signMachO(data, "tool", options, error));

  macho::Image image;
  signature::EmbeddedSignature embedded;
  REQUIRE(macho::parseImage(data, image, error));
  REQUIRE(signature::readEmbeddedSignature(data, image, embedded, error));
  cms::SignedData signedData;
  REQUIRE(verify::checkCMS(embedded, signedData, error) == verify::VALID);
  REQUIRE(!signedData.timestampChain.empty());
  const util::Bytes root = signedData.chain.back().der;
  const util::Bytes authority = signedData.timestampChain.back().der;
  REQUIRE(root != authority);

  CHECK_EQ(verify::checkCMS(embedded, signedData, error,
                              [&](const util::Bytes &der) {
                                return der == root;
                              }),
           verify::UNTRUSTED);
  CHECK_EQ(error,
           "the time-stamp of code signed under Apple's root is from another "
           "authority");
  CHECK_EQ(verify::checkCMS(embedded, signedData, error,
                              [&](const util::Bytes &der) {
                                return der == root || der == authority;
                              }),
           verify::VALID);
}

TEST("identifiers with a certificate have no UUID") {
  // Apple's codesign on macOS 26 gave "rsa-macos11" to a program of that
  // name signed with a certificate; ad hoc, it adds the UUID.
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity(pki.identityPEM, {},
                                identity::getLookupPolicy(), found, error));
  const identity::CertificateSigner signer(found, 0);
  sign::Options options;
  options.signer = &signer;
  util::Bytes data = harness::readMachO("arm64-exe");
  REQUIRE(sign::signMachO(data, "rsa-macos11", options, error));

  macho::Image image;
  signature::EmbeddedSignature embedded;
  REQUIRE(macho::parseImage(data, image, error));
  REQUIRE(signature::readEmbeddedSignature(data, image, embedded, error));
  CHECK_EQ(embedded.getPrimary().identifier, "rsa-macos11");
}

TEST("designated requirements under other roots name a certificate") {
  // DRMaker::nonAppleAnchor() in Apple's drmaker.cpp: the last certificate
  // from the leaf up with the organization of the leaf. Apple's codesign
  // on macOS 26 wrote 'certificate leaf = H"..."' for a leaf whose
  // organization differs from the one of its intermediate.
  struct Case {
    std::vector<std::string> organizations;
    const char *position;
    size_t slot;
  } cases[] = {
      {{"Org", "Org", "Org"}, "root", 2},
      {{"Org", "CA", "CA"}, "leaf", 0},
      {{"Org", "Org", "Root"}, "1", 1},
      {{"", "Org", "Org"}, "leaf", 0},
      {{"Org", "", "Org"}, "leaf", 0},
      {{"Org", "org", "Org"}, "leaf", 0},
      {{"Org"}, "root", 0},
      {{""}, "leaf", 0},
  };

  for (const Case &entry : cases) {
    std::string name;

    for (const std::string &organization : entry.organizations)
      name += "/" + organization;

    ut::Context context(name);
    const std::vector<x509::Certificate> chain = makeChain(
        entry.organizations);
    const std::string text =
        identity::makeDesignatedRequirement("a.b", chain);
    CHECK_EQ(text, std::string("identifier \"a.b\" and certificate ") +
                       entry.position + " = H\"" + sha1Of(chain[entry.slot]) +
                       "\"");

    // The signer compiles it; decompiled, it is the same text.
    util::Bytes blob;
    std::string error, decompiled;
    REQUIRE(requirements::compileExpression(text, blob, error));
    REQUIRE(requirements::decompile(blob, decompiled, error));
    CHECK_EQ(decompiled, text);
  }
}

TEST("designated requirements under Apple Root CA - G3") {
  std::string error;
  x509::Certificate leaf, issuer, root;
  leaf.commonName = "Apple Distribution: Example (ABCDE12345)";

  for (const util::Bytes &der : identity::getAppleIntermediates()) {
    REQUIRE(x509::parseCertificate(der, issuer, error));

    if (issuer.subject["OU"] == "G6")
      break;
  }

  for (const util::Bytes &der : identity::getAppleRoots()) {
    REQUIRE(x509::parseCertificate(der, root, error));

    if (root.subjectName == issuer.issuer)
      break;
  }

  REQUIRE(root.commonName == "Apple Root CA - G3");
  CHECK_EQ(identity::makeDesignatedRequirement("a.b", {leaf, issuer, root}),
           "identifier \"a.b\" and anchor apple generic and certificate "
           "leaf[subject.CN] = \"Apple Distribution: Example (ABCDE12345)\" "
           "and certificate 1[field.1.2.840.113635.100.6.2.1] /* exists */");
}
