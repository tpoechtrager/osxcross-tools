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

#include "common/codesign/profile/match.h"

#include "test-framework/test.h"

namespace {

plist::Value strings(const std::vector<std::string> &texts) {
  plist::Value array = plist::makeArray();

  for (const std::string &text : texts)
    array.append(plist::makeString(text));

  return array;
}

profile::Profile makeProfile() {
  profile::Profile profile;
  profile.name = "P";
  profile.platforms = {"iOS"};
  profile.prefixes = {"PREFIX9999"};
  profile.teams = {"TEAM123456"};
  profile.entitlements = plist::makeDict();
  profile.entitlements.set("application-identifier",
                           plist::makeString("PREFIX9999.com.example.*"));
  profile.entitlements.set("com.apple.developer.team-identifier",
                           plist::makeString("TEAM123456"));
  profile.entitlements.set("get-task-allow", plist::makeBoolean(false));
  profile.entitlements.set("keychain-access-groups",
                           strings({"PREFIX9999.*", "com.apple.token"}));
  profile.entitlements.set("aps-environment",
                           plist::makeString("production"));
  profile.entitlements.set("com.apple.developer.associated-domains",
                           plist::makeString("*"));
  profile.entitlements.set(
      "com.apple.developer.icloud-container-environment",
      strings({"Development", "Production"}));
  profile.entitlements.set("com.apple.developer.icloud-container-identifiers",
                           strings({"iCloud.a", "iCloud.b"}));
  profile.entitlements.set("com.apple.security.application-groups",
                           strings({"group.a"}));
  profile.entitlements.set("org.example.list", strings({"A", "B"}));
  return profile;
}

// Whether the profile allows the value for the key.
bool allows(const std::string &key, const plist::Value &value,
            bool macOS = false) {
  std::string error;
  return profile::checkEntitlement(makeProfile(), key, value, macOS,
                                   "TEAM123456", error);
}

plist::Value text(const std::string &value) {
  return plist::makeString(value);
}

} // unnamed namespace

TEST("bundle identifiers and platforms of a profile") {
  profile::Profile profile = makeProfile();
  std::string prefix;
  REQUIRE(profile::getAppPrefix(profile, prefix));
  CHECK_EQ(prefix, "PREFIX9999");
  CHECK(profile::matchesBundleIdentifier(profile, "com.example.app"));
  CHECK(profile::matchesBundleIdentifier(profile, "com.example.app.share"));
  CHECK(!profile::matchesBundleIdentifier(profile, "com.example"));
  CHECK(!profile::matchesBundleIdentifier(profile, "com.examples.app"));
  CHECK(!profile::matchesBundleIdentifier(profile, ""));
  CHECK(profile::matchesPattern("*", "a"));
  // Only a whole component is a wildcard.
  CHECK(!profile::matchesPattern("org.example*", "org.examples"));
  CHECK(profile::matchesPlatform(profile, "iphoneos"));
  CHECK(profile::matchesPlatform(profile, "watchos"));
  CHECK(!profile::matchesPlatform(profile, "appletvos"));
  CHECK(!profile::matchesPlatform(profile, "macosx"));

  profile.prefixes = {"OTHER"};
  CHECK(!profile::getAppPrefix(profile, prefix));
}

TEST("the entitlements that a profile allows") {
  CHECK(allows("application-identifier", text("PREFIX9999.com.example.a")));
  CHECK(!allows("application-identifier", text("TEAM123456.com.example.a")));
  CHECK(!allows("application-identifier", text("PREFIX9999.com.example.*")));
  CHECK(allows("com.apple.developer.team-identifier", text("TEAM123456")));
  CHECK(!allows("com.apple.developer.team-identifier", text("OTHER")));
  CHECK(allows("get-task-allow", plist::makeBoolean(false)));
  CHECK(!allows("get-task-allow", plist::makeBoolean(true)));
  CHECK(!allows("get-task-allow", text("true")));
  CHECK(allows("keychain-access-groups",
               strings({"PREFIX9999.a", "com.apple.token"})));
  CHECK(!allows("keychain-access-groups", strings({"OTHER.a"})));
  CHECK(!allows("keychain-access-groups", strings({"PREFIX9999.*"})));
  CHECK(!allows("keychain-access-groups", text("PREFIX9999.a")));
  CHECK(allows("aps-environment", text("production")));
  CHECK(!allows("aps-environment", text("development")));
  CHECK(!allows("com.apple.developer.aps-environment", text("production")));
  CHECK(allows("com.apple.developer.associated-domains",
               strings({"applinks:a.org"})));
  CHECK(!allows("com.apple.developer.associated-domains",
                plist::makeInteger(1)));
  CHECK(allows("com.apple.developer.icloud-container-environment",
               text("Production")));
  CHECK(allows("com.apple.developer.icloud-container-identifiers",
               strings({"iCloud.b"})));
  CHECK(!allows("com.apple.developer.icloud-container-identifiers",
                strings({"iCloud.b", "iCloud.c"})));
  CHECK(!allows("org.example.unknown", plist::makeBoolean(true)));
  // False only stands for a known capability.
  CHECK(allows("com.apple.developer.healthkit", plist::makeBoolean(false)));
  CHECK(!allows("org.example.unknown", plist::makeBoolean(false)));
  // False does not stand for a string or a list.
  CHECK(!allows("com.apple.developer.team-identifier",
                plist::makeBoolean(false)));
  CHECK(!allows("keychain-access-groups", plist::makeBoolean(false)));
  CHECK(!allows("aps-environment", plist::makeBoolean(false)));
  // Unknown keys are compared exactly.
  CHECK(allows("org.example.list", strings({"A", "B"})));
  CHECK(!allows("org.example.list", strings({"A"})));
  CHECK(!allows("org.example.list", text("A")));

  std::string error;
  CHECK(!profile::checkEntitlement(makeProfile(), "org.example.unknown",
                                   plist::makeBoolean(true), false, "",
                                   error));
  CHECK_EQ(error, "Provisioning profile \"P\" doesn't include the "
                  "org.example.unknown entitlement.");
}

TEST("entitlements of macOS that need no profile") {
  const plist::Value yes = plist::makeBoolean(true);

  for (const char *key :
       {"com.apple.security.app-sandbox", "com.apple.security.cs.allow-jit",
        "com.apple.security.files.user-selected.read-only",
        "com.apple.security.get-task-allow",
        "com.apple.application-identifier"}) {
    ut::Context context(key);
    CHECK(!profile::needsProfile(key, yes, true, "TEAM123456"));
    CHECK(profile::needsProfile(key, yes, false, "TEAM123456"));
  }

  for (const char *key : {"keychain-access-groups", "get-task-allow",
                          "com.apple.security.private-thing",
                          "com.apple.developer.team-identifier"})
    CHECK(profile::needsProfile(key, yes, true, "TEAM123456"));

  const char *const groups = "com.apple.security.application-groups";
  CHECK(!profile::needsProfile(groups, strings({"TEAM123456.a"}), true,
                               "TEAM123456"));
  CHECK(profile::needsProfile(groups, strings({"TEAM123456.a", "group.a"}),
                              true, "TEAM123456"));

  for (const char *group :
       {"TEAM123456.*", "TEAM123456.a.*", "TEAM123456.$(X)"}) {
    ut::Context context(group);
    CHECK(profile::needsProfile(groups, strings({group}), true, "TEAM123456"));
  }

  CHECK(allows(groups, strings({"TEAM123456.a", "group.a"}), true));
  CHECK(!allows(groups, strings({"TEAM123456.a"}), false));
  CHECK(!allows(groups, strings({"group.b"}), true));
}
