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

// Provisioning profiles: tests/scripts/mkprofile.py, and what codesign does
// with a profile in a bundle. Measured with Apple's codesign on macOS 26:
// it seals embedded.mobileprovision (iOS) and
// Contents/embedded.provisionprofile (macOS) as resources and does not
// read them. A profile that is not one, an expired one and entitlements
// that the profile does not allow all sign and verify; a changed profile
// breaks the seal.

#include <string>

#include "common/base/util/file.h"
#include "harness/bundles.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "harness/program.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Runs mkprofile.py with the profile signer of 'pki' and returns the path.
std::string makeProfile(const std::string &pki, const std::string &name,
                        const std::vector<std::string> &options) {
  const std::string path = ut::tmpDir() + "/" + name;
  std::vector<std::string> command = {
      harness::requirePython(), "-I",
      ut::sourceDir() + "/tests/scripts/mkprofile.py", "--out", path,
      "--signer", pki + "/profile-signing-identity.pem", "--team",
      "TEAM123456", "--openssl", harness::requireOpenSSL()};
  command.insert(command.end(), options.begin(), options.end());
  const ut::RunResult result =
      ut::runProcess(command, {"PATH=/usr/bin:/bin"});
  REQUIRE(result.exitCode == 0);
  return path;
}

// The fields of the profile, as Python's plistlib reads the content that
// openssl cms -verify checked against the root of 'pki'.
std::string readProfile(const std::string &pki, const std::string &path) {
  harness::runOpenSSL({"cms", "-verify", "-inform", "DER", "-in", path,
                       "-CAfile", pki + "/root.pem", "-purpose", "any",
                       "-out", ut::tmpDir() + "/profile.plist"});
  return harness::runPython(
             "import plistlib, sys\n"
             "p = plistlib.load(open('profile.plist', 'rb'))\n"
             "e = p['Entitlements']\n"
             "print(p['AppIDName'], p['ApplicationIdentifierPrefix'],\n"
             "      p['TeamIdentifier'], p['Platform'],\n"
             "      len(p['DeveloperCertificates']),\n"
             "      p.get('ProvisionedDevices'),\n"
             "      p.get('ProvisionsAllDevices'),\n"
             "      p['ExpirationDate'] > p['CreationDate'])\n"
             "for k in sorted(e): print(k, e[k])\n")
      .out;
}

std::string writeEntitlements(const std::string &appID) {
  const std::string path = ut::tmpDir() + "/entitlements.plist";
  REQUIRE(ut::writeFile(
      path, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<plist version=\"1.0\"><dict>"
            "<key>application-identifier</key><string>TEAM123456." +
                appID + "</string><key>get-task-allow</key><true/>"
                        "</dict></plist>\n"));
  return path;
}

} // unnamed namespace

TEST("mkprofile.py writes a signed property list") {
  const std::string pki = harness::makeApplePKI();
  std::string profile = makeProfile(
      pki, "dev.mobileprovision",
      {"--app-id", "com.example.app", "--certificate",
       pki + "/development.pem", "--device", "00008030-0001", "--device",
       "00008030-0002", "--development"});
  CHECK_EQ(readProfile(pki, profile),
           "Test com.example.app ['TEAM123456'] ['TEAM123456'] ['iOS'] 1 "
           "['00008030-0001', '00008030-0002'] None True\n"
           "application-identifier TEAM123456.com.example.app\n"
           "com.apple.developer.team-identifier TEAM123456\n"
           "get-task-allow True\n"
           "keychain-access-groups ['TEAM123456.*']\n");

  profile = makeProfile(pki, "mac.provisionprofile",
                        {"--app-id", "com.example.app", "--platform", "OSX",
                         "--all-devices", "--days", "-1", "--entitlement",
                         "com.apple.security.app-sandbox=true"});
  CHECK_EQ(readProfile(pki, profile),
           "Test com.example.app ['TEAM123456'] ['TEAM123456'] ['OSX'] 0 "
           "None True False\n"
           "com.apple.application-identifier TEAM123456.com.example.app\n"
           "com.apple.developer.team-identifier TEAM123456\n"
           "com.apple.security.app-sandbox True\n"
           "get-task-allow False\n");
}

TEST("an iOS app seals its profile as a resource") {
  const std::string pki = harness::makeApplePKI();
  const std::string profile = makeProfile(
      pki, "dev.mobileprovision",
      {"--app-id", "com.example.mobile", "--certificate",
       pki + "/development.pem", "--development"});
  const std::string app = harness::makeShallowApp();
  std::string data;
  REQUIRE(ut::readFile(profile, data));
  REQUIRE(ut::writeFile(app + "/embedded.mobileprovision", data));

  ut::RunResult result = harness::runCodesign(
      {"-s", "Test Person", "--keychain", pki, "--deep",
       "--entitlements", writeEntitlements("com.example.mobile"), app});
  REQUIRE(result.exitCode == 0);

  const harness::BundleCheck check = harness::checkBundle(
      app, app + "/Mobile", app + "/Info.plist");
  CHECK_EQ(check.errors, "");
  CHECK_CONTAINS("," + check.files2 + ",", ",embedded.mobileprovision,");
  CHECK_CONTAINS("," + check.files + ",", ",embedded.mobileprovision,");

  REQUIRE(ut::writeFile(app + "/embedded.mobileprovision", data + "x"));
  result = harness::runCodesign({"-v", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": a sealed resource is missing or invalid\n"
                             "file modified: " +
                           util::getRealPath(app) +
                           "/embedded.mobileprovision\n");
}

TEST("codesign does not read the profile") {
  // Neither the content, nor the expiration date, nor whether the
  // entitlements fit the profile matter, as with Apple's codesign.
  const std::string pki = harness::makeApplePKI();
  const std::string expired = makeProfile(
      pki, "expired.mobileprovision",
      {"--app-id", "com.example.mobile", "--days", "-10"});
  std::string expiredData;
  REQUIRE(ut::readFile(expired, expiredData));

  for (const std::string &content :
       {std::string("not a profile\n"), expiredData}) {
    ut::Context context(content.size() < 20 ? "garbage" : "expired");
    const std::string app = harness::makeShallowApp();
    REQUIRE(ut::writeFile(app + "/embedded.mobileprovision", content));
    ut::RunResult result = harness::runCodesign(
        {"-f", "-s", "Apple Distribution", "--keychain", pki, "--deep",
         "--entitlements", writeEntitlements("com.example.other"), app});
    CHECK_EQ(result.exitCode, 0);
    result = harness::runCodesign({"-v", "--deep", app});
    CHECK_EQ(result.exitCode, 0);
  }
}

TEST("a macOS app seals its profile as a resource of version 2 only") {
  // Apple's rules: "^embedded\.provisionprofile$" (weight 20) in rules2
  // wins over the nested code of "^[^/]+$" (weight 10); rules (version 1)
  // cover only Resources/ and version.plist.
  const std::string pki = harness::makeApplePKI();
  const std::string profile = makeProfile(
      pki, "mac.provisionprofile",
      {"--app-id", "com.example.app", "--platform", "OSX"});
  const std::string app = harness::makeMacApp();
  std::string data;
  REQUIRE(ut::readFile(profile, data));
  REQUIRE(ut::writeFile(app + "/Contents/embedded.provisionprofile", data));

  const ut::RunResult result = harness::runCodesign(
      {"-s", "Apple Distribution", "--keychain", pki, "--deep", app});
  REQUIRE(result.exitCode == 0);

  const harness::BundleCheck check =
      harness::checkBundle(app + "/Contents", app + "/Contents/MacOS/App",
                           app + "/Contents/Info.plist");
  CHECK_EQ(check.errors, "");
  CHECK_CONTAINS("," + check.files2 + ",", ",embedded.provisionprofile,");
  CHECK_NOT_CONTAINS(check.files, "embedded.provisionprofile");
}
