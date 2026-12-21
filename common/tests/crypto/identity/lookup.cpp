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

#include "common/crypto/identity/lookup.h"

#include <cstdlib>

#include "common/tests/harness/certificates.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

bool isInstaller(const x509::Certificate &leaf) {
  return leaf.commonName.find("Installer") != std::string::npos;
}

identity::LookupPolicy installerPolicy() {
  identity::LookupPolicy policy;
  policy.passwordVariable = "OSXCROSS_TEST_LOOKUP_PASSWORD";
  policy.passwordFileVariable = "OSXCROSS_TEST_LOOKUP_PASSWORD_FILE";
  policy.isEligible = isInstaller;
  policy.ineligibleMessage = "the identity is not an installer identity";
  return policy;
}

// A keychain directory with the identity files of the PKI 'kinds'.
std::string makeKeychain(const std::string &pki,
                         const std::vector<std::string> &kinds) {
  const std::string dir = ut::tmpDir() + "/lookup-keychain";
  REQUIRE(ut::makeDirs(dir));

  for (const std::string &kind : kinds) {
    std::string content;
    REQUIRE(ut::readFile(pki + "/" + kind + "-identity.pem", content));
    REQUIRE(ut::writeFile(dir + "/" + kind + ".pem", content));
  }

  return dir;
}

} // unnamed namespace

TEST("without eligibility a common name of two kinds is ambiguous") {
  const std::string pki = harness::makeApplePKI();
  const std::string dir =
      makeKeychain(pki, {"developer-id", "developer-id-installer"});
  x509::Identity found;
  std::string error;
  CHECK(!identity::findIdentity("Developer ID", {dir},
                                identity::LookupPolicy(), found, error));
  CHECK(error.find("ambiguous") != std::string::npos);
}

TEST("eligibility is applied before the match is decided") {
  const std::string pki = harness::makeApplePKI();
  const std::string dir =
      makeKeychain(pki, {"developer-id", "developer-id-installer"});
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity("Developer ID", {dir}, installerPolicy(),
                                 found, error));
  CHECK_EQ(found.chain.front().commonName,
           "Developer ID Installer: Test Org (TEAM123456)");
  CHECK(!identity::findIdentity("Application", {dir}, installerPolicy(), found,
                                error));
  CHECK_EQ(error, "Application: no identity found");
}

TEST("a file with one identity of another kind is refused") {
  const std::string pki = harness::makeApplePKI();
  x509::Identity found;
  std::string error;
  CHECK(identity::findIdentity(pki + "/developer-id-identity.pem", {},
                               identity::LookupPolicy(), found, error));
  CHECK(!identity::findIdentity(pki + "/developer-id-identity.pem", {},
                                installerPolicy(), found, error));
  CHECK(error.find("the identity is not an installer identity") !=
        std::string::npos);
  CHECK(identity::findIdentity(pki + "/mac-installer-identity.pem", {},
                               installerPolicy(), found, error));
}

#ifndef _WIN32
TEST("a PKCS#12 password comes from the variable of the policy") {
  const std::string pki = harness::makeApplePKI();
  const std::string dir = ut::tmpDir() + "/lookup-p12";
  std::string content;
  REQUIRE(ut::makeDirs(dir));
  REQUIRE(ut::readFile(pki + "/mac-installer.p12", content));
  REQUIRE(ut::writeFile(dir + "/a.p12", content));
  x509::Identity found;
  std::string error;

  setenv("OSXCROSS_TEST_LOOKUP_PASSWORD", "wrong", 1);
  CHECK(!identity::findIdentity("Mac Developer Installer", {dir},
                                installerPolicy(), found, error));
  setenv("OSXCROSS_TEST_LOOKUP_PASSWORD", "test", 1);
  CHECK(identity::findIdentity("Mac Developer Installer", {dir},
                               installerPolicy(), found, error));
  setenv("OSXCROSS_TEST_LOOKUP_PASSWORD_FILE", "/nonexistent", 1);
  CHECK(!identity::findIdentity("Mac Developer Installer", {dir},
                                installerPolicy(), found, error));
  CHECK_EQ(error,
           "set only one of OSXCROSS_TEST_LOOKUP_PASSWORD and "
           "OSXCROSS_TEST_LOOKUP_PASSWORD_FILE");
  unsetenv("OSXCROSS_TEST_LOOKUP_PASSWORD");
  unsetenv("OSXCROSS_TEST_LOOKUP_PASSWORD_FILE");
}
#endif
