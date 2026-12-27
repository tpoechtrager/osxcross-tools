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

#include "common/codesign/profile/profile.h"

#include <ctime>

#include "common/base/util/text.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/profiles.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

util::Bytes readBytes(const std::string &path) {
  std::string data;
  REQUIRE(ut::readFile(path, data));
  return util::toBytes(data);
}

// The test root in place of Apple's.
profile::TrustSettings getTestTrust(const std::string &pki) {
  harness::runOpenSSL({"x509", "-in", pki + "/root.pem", "-outform", "DER",
                       "-out", pki + "/root.der"});
  profile::TrustSettings trust;
  trust.roots.push_back(readBytes(pki + "/root.der"));
  return trust;
}

std::string join(const std::vector<std::string> &strings) {
  std::string text;

  for (const std::string &string : strings)
    text += (text.empty() ? "" : ",") + string;

  return text;
}

int64_t now() { return static_cast<int64_t>(time(nullptr)); }

} // unnamed namespace

TEST("a profile of each of the two signer policies") {
  const std::string pki = harness::makeApplePKI();
  const profile::TrustSettings trust = getTestTrust(pki);
  profile::Profile profile;
  std::string error;
  const std::string ios = harness::makeProfile(
      pki, "ios.mobileprovision",
      {"--app-id", "com.example.app", "--prefix", "PREFIX9999", "--uuid",
       "11111111-2222-3333-4444-555555555555", "--name", "My Profile",
       "--certificate", pki + "/development.pem", "--device", "0000-1",
       "--development", "--platform", "iOS", "--platform", "xrOS"});

  REQUIRE(profile::read(readBytes(ios), trust, now(), profile, error));
  CHECK_EQ(profile.name, "My Profile");
  CHECK_EQ(profile.uuid, "11111111-2222-3333-4444-555555555555");
  CHECK_EQ(join(profile.teams), "TEAM123456");
  CHECK_EQ(join(profile.prefixes), "PREFIX9999");
  CHECK_EQ(join(profile.platforms), "iOS,xrOS");
  CHECK_EQ(join(profile.devices), "0000-1");
  CHECK_EQ(profile.certificates.size(), 1u);
  CHECK_EQ(profile.entitlements["application-identifier"].string,
           "PREFIX9999.com.example.app");
  CHECK(profile::getType(profile) == profile::DEVELOPMENT);
  CHECK(profile.data == readBytes(ios));
  CHECK(profile.expires > profile.created);

  const std::string mac = harness::makeProfile(
      pki, "mac.provisionprofile",
      {"--app-id", "com.example.app", "--platform", "OSX", "--all-devices",
       "--certificate", pki + "/developer-id.pem"},
      "mac-profile-signing");
  REQUIRE(profile::read(readBytes(mac), trust, now(), profile, error));
  CHECK(profile::getType(profile) == profile::DEVELOPER_ID);

  // An expired profile is read; the caller decides.
  const std::string old = harness::makeProfile(
      pki, "old.mobileprovision",
      {"--app-id", "com.example.app", "--created", "30", "--days", "10",
       "--certificate", pki + "/distribution.pem"});
  REQUIRE(profile::read(readBytes(old), trust, now(), profile, error));
  CHECK(profile.expires < now());
  CHECK(profile::getType(profile) == profile::APPSTORE);

  // Without the test root, nothing of the test PKI is trusted.
  CHECK(!profile::read(readBytes(ios), profile::getAppleTrust(), now(),
                       profile, error));
  CHECK_CONTAINS(error, "Apple iPhone OS Provisioning Profile Signing");
  CHECK_CONTAINS(error, "Apple iPhone Certification Authority");
}

TEST("a signer with the iOS name may satisfy the macOS policy") {
  const std::string pki = harness::makeApplePKI();
  const std::string path = harness::makeProfile(
      pki, "overlap.mobileprovision",
      {"--app-id", "com.example.app", "--certificate",
       pki + "/development.pem"},
      "overlap-profile-signing");
  profile::Profile profile;
  std::string error;
  CHECK(profile::read(readBytes(path), getTestTrust(pki), now(), profile,
                      error));
}

TEST("profiles of other signers and damaged ones are rejected") {
  const std::string pki = harness::makeApplePKI();
  const profile::TrustSettings trust = getTestTrust(pki);
  const std::vector<std::string> options = {
      "--app-id", "com.example.app", "--certificate",
      pki + "/development.pem"};
  profile::Profile profile;
  std::string error;

  // A developer certificate, the old test signer directly below the root,
  // and the leaf of a developer used as the issuer of a signer.
  for (const char *signer :
       {"development", "profile-signing", "developer-id"}) {
    ut::Context context(signer);
    const std::string path =
        harness::makeProfile(pki, "bad.mobileprovision", options, signer);
    CHECK(!profile::read(readBytes(path), trust, now(), profile, error));
    CHECK_CONTAINS(error, "is not one of Apple's for provisioning profiles");
  }

  const std::string good =
      harness::makeProfile(pki, "good.mobileprovision", options);
  const util::Bytes data = readBytes(good);

  util::Bytes changed = data;
  const std::string text = util::toString(data);
  const size_t at = text.find("com.example.app");
  REQUIRE(at != std::string::npos);
  changed[at] = 'C';
  CHECK(!profile::read(changed, trust, now(), profile, error));
  CHECK_EQ(error, "the CMS signature does not match the content");

  for (size_t size : {size_t(0), size_t(10), data.size() / 2,
                      data.size() - 1}) {
    ut::Context context(std::to_string(size));
    changed.assign(data.begin(), data.begin() + size);
    CHECK(!profile::read(changed, trust, now(), profile, error));
  }

  CHECK(!profile::read(util::Bytes(profile::MaxSize + 1), trust, now(),
                       profile, error));
  CHECK_CONTAINS(error, "too large");

  // Made in the future.
  CHECK(!profile::read(data, trust, now() - 3 * 24 * 3600, profile, error));
  CHECK_CONTAINS(error, "not plausible");

  for (const char *key :
       {"UUID", "Name", "TeamIdentifier", "Platform", "CreationDate",
        "ExpirationDate", "DeveloperCertificates", "Entitlements"}) {
    ut::Context context(key);
    std::vector<std::string> dropped = options;
    dropped.insert(dropped.end(), {"--drop", key});
    const std::string path =
        harness::makeProfile(pki, "drop.mobileprovision", dropped);
    CHECK(!profile::read(readBytes(path), trust, now(), profile, error));
  }
}

TEST("the types of profiles") {
  profile::Profile profile;
  profile.platforms = {"iOS"};
  CHECK(profile::getType(profile) == profile::APPSTORE);
  profile.devices = {"0000-1"};
  CHECK(profile::getType(profile) == profile::ADHOC);
  profile.entitlements = plist::makeDict();
  profile.entitlements.set("get-task-allow", plist::makeBoolean(true));
  CHECK(profile::getType(profile) == profile::DEVELOPMENT);
  profile.devices.clear();
  profile.provisionsAllDevices = true;
  CHECK(profile::getType(profile) == profile::ENTERPRISE);
  profile.platforms = {"OSX"};
  CHECK(profile::getType(profile) == profile::DEVELOPER_ID);
  CHECK_EQ(profile::getTypeName(profile::DEVELOPMENT, false),
           "iOS App Development");
  CHECK_EQ(profile::getTypeName(profile::APPSTORE, true), "Mac App Store");
}
