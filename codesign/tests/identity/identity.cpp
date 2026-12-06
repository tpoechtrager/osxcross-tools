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
#include "identity/keychain.h"

#include "framework/test.h"
#include "harness/certificates.h"
#include "harness/fixtures.h"
#include "macho/image.h"
#include "sign/macho.h"
#include "signature/embedded.h"

namespace {

// The signer of the test PKI with another team ID in the CodeDirectory.
class OtherTeamSigner : public identity::CertificateSigner {
public:
  using identity::CertificateSigner::CertificateSigner;
  std::string getTeamID() const override { return "OTHERTEAM1"; }
};

} // unnamed namespace

TEST("the team ID is only compared for Apple's developer certificates") {
  // Apple's codesign compares it with the organizational unit only for
  // chains under Apple's root; the test PKI has its own.
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity(pki.identityPEM, {}, found, error));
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
  CHECK(identity::verifyCMS(embedded, error));
}

TEST("no team ID from certificates outside of Apple's PKI") {
  // Apple's codesign on macOS 26 wrote no team ID for a certificate of a
  // test CA with an organizational unit.
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity(pki.identityPEM, {}, found, error));
  REQUIRE(found.chain.front().subject.at("OU") == "TEAM123456");
  CHECK_EQ(identity::CertificateSigner(found, 0).getTeamID(), "");
}

TEST("identifiers with a certificate have no UUID") {
  // Apple's codesign on macOS 26 gave "rsa-macos11" to a program of that
  // name signed with a certificate; ad hoc, it adds the UUID.
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity(pki.identityPEM, {}, found, error));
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
