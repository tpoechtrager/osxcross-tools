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

#include "common/codesign/profile/check.h"

#include "common/base/macho/macho.h"
#include "test-framework/test.h"

namespace {

const util::Bytes Certificate = {1, 2, 3};

plist::Value strings(const std::vector<std::string> &texts) {
  plist::Value array = plist::makeArray();

  for (const std::string &text : texts)
    array.append(plist::makeString(text));

  return array;
}

macho::Image image(uint32_t cpu, const std::vector<uint32_t> &platforms) {
  macho::Image result;
  result.cpuType = cpu;

  for (uint32_t platform : platforms)
    result.buildVersions.push_back({platform, 0, 0});

  return result;
}

// The name of the row for the images, or "" for an error.
std::string getRow(const std::vector<macho::Image> &images) {
  const profile::PlatformRules *rules = nullptr;
  std::string error;

  if (!profile::getCodeRules(images, rules, error))
    return std::string();

  return macho::getPlatformName(rules->platform);
}

const profile::PlatformRules &getRules(uint32_t platform) {
  const profile::PlatformRules *rules = profile::getPlatformRules(platform);
  REQUIRE(rules != nullptr);
  return *rules;
}

profile::Profile makeProfile(const std::string &appIDKey,
                             const std::string &platform) {
  profile::Profile profile;
  profile.name = "P";
  profile.platforms = {platform};
  profile.prefixes = {"PREFIX9999"};
  profile.teams = {"TEAM123456"};
  profile.certificates = {Certificate};
  profile.expires = 2000;
  profile.entitlements = plist::makeDict();
  profile.entitlements.set(appIDKey,
                           plist::makeString("PREFIX9999.org.example.*"));
  profile.entitlements.set("get-task-allow", plist::makeBoolean(true));
  return profile;
}

profile::SignedSlice makeSlice(const std::string &appIDKey,
                               const std::string &appID) {
  profile::SignedSlice slice;
  slice.arch = "arm64";
  slice.certificate = Certificate;
  slice.teamID = "TEAM123456";
  slice.entitlements = plist::makeDict();

  if (!appIDKey.empty())
    slice.entitlements.set(appIDKey, plist::makeString(appID));

  return slice;
}

std::string join(const std::vector<std::string> &problems) {
  std::string text;

  for (const std::string &problem : problems)
    text += problem + "\n";

  return text;
}

std::string check(const profile::Profile &profile, uint32_t platform,
                  const profile::SignedSlice &slice, int64_t now = 1000) {
  return join(profile::checkProfile(profile, getRules(platform),
                                    "org.example.a", {slice}, now));
}

} // unnamed namespace

TEST("the rules of code follow its platforms") {
  const uint32_t arm = macho::CPUTypeARM64, x86 = macho::CPUTypeX8664;
  CHECK_EQ(getRow({image(arm, {macho::PlatformIOS})}), "iOS");
  // An old object for an Intel CPU is for a simulator.
  CHECK_EQ(getRow({image(x86, {macho::PlatformIOS})}), "iOS Simulator");
  CHECK_EQ(getRow({image(arm, {macho::PlatformIOSSimulator}),
                   image(x86, {macho::PlatformIOS})}),
           "iOS Simulator");
  CHECK_EQ(getRow({image(arm, {macho::PlatformMacOS,
                               macho::PlatformMacCatalyst})}),
           "Mac Catalyst");
  CHECK_EQ(getRow({image(arm, {})}), "");
  CHECK_EQ(getRow({image(arm, {99})}), "");
  CHECK_EQ(getRow({image(arm, {macho::PlatformIOS, macho::PlatformTVOS})}),
           "");
  CHECK_EQ(getRow({image(arm, {macho::PlatformIOS}),
                   image(x86, {macho::PlatformMacOS})}),
           "");
  CHECK_EQ(getRow({}), "");
  CHECK_EQ(profile::getProfilePath(getRules(macho::PlatformMacCatalyst)),
           std::string("Contents/embedded.provisionprofile"));
  CHECK_EQ(profile::getProfilePath(getRules(macho::PlatformWatchOS)),
           std::string("embedded.mobileprovision"));
}

TEST("a signature that fits its profile has no problems") {
  CHECK_EQ(check(makeProfile("application-identifier", "iOS"),
                 macho::PlatformIOS,
                 makeSlice("application-identifier",
                           "PREFIX9999.org.example.a")),
           "");
  CHECK_EQ(check(makeProfile("com.apple.application-identifier", "OSX"),
                 macho::PlatformMacOS, makeSlice("", "")),
           "");
}

TEST("each rule of a profile has a problem of its own") {
  const profile::Profile profile =
      makeProfile("application-identifier", "iOS");
  const profile::SignedSlice good =
      makeSlice("application-identifier", "PREFIX9999.org.example.a");

  CHECK_EQ(check(profile, macho::PlatformIOS, good, 2000),
           "the profile \"P\" has expired\n");
  CHECK_CONTAINS(check(profile, macho::PlatformTVOS, good),
                 "the profile \"P\" is not one for tvOS\n");

  profile::SignedSlice slice = good;
  slice.certificate = {4};
  slice.teamID = "OTHER12345";
  CHECK_EQ(check(profile, macho::PlatformIOS, slice),
           "arm64: the profile \"P\" does not include the signing "
           "certificate\n"
           "arm64: the profile \"P\" is not one of the team OTHER12345\n");

  slice = good;
  slice.certificate.clear();
  CHECK_EQ(check(profile, macho::PlatformIOS, slice),
           "arm64: an ad hoc signature cannot use a profile\n");

  // The team is not the prefix, and another app of the wildcard is not this
  // one.
  for (const char *appID :
       {"TEAM123456.org.example.a", "PREFIX9999.org.example.b"}) {
    ut::Context context(appID);
    CHECK_EQ(check(profile, macho::PlatformIOS,
                   makeSlice("application-identifier", appID)),
             "arm64: the application-identifier entitlement is not "
             "PREFIX9999.org.example.a\n");
  }

  CHECK_EQ(check(profile, macho::PlatformIOS, makeSlice("", "")),
           "arm64: the signature has no application-identifier entitlement\n");

  slice = good;
  slice.entitlements.set("aps-environment", plist::makeString("production"));
  slice.entitlements.set("keychain-access-groups",
                         strings({"OTHER12345.a"}));
  const std::string problems = check(profile, macho::PlatformIOS, slice);
  CHECK_CONTAINS(problems, "aps-environment");
  CHECK_CONTAINS(problems, "keychain-access-groups");

  CHECK_CONTAINS(join(profile::checkProfile(
                     profile, getRules(macho::PlatformIOS), "com.other",
                     {good}, 1000)),
                 "does not cover PREFIX9999.com.other\n");
  CHECK_CONTAINS(join(profile::checkProfile(
                     profile, getRules(macho::PlatformIOS), "", {good}, 1000)),
                 "does not seal a CFBundleIdentifier\n");
}

TEST("Mac Catalyst may have the application identifier under both keys") {
  profile::Profile profile =
      makeProfile("com.apple.application-identifier", "OSX");
  profile.entitlements.set("application-identifier",
                           plist::makeString("PREFIX9999.org.example.*"));
  profile::SignedSlice slice = makeSlice("com.apple.application-identifier",
                                         "PREFIX9999.org.example.a");
  slice.entitlements.set("application-identifier",
                         plist::makeString("PREFIX9999.org.example.a"));
  CHECK_EQ(check(profile, macho::PlatformMacCatalyst, slice), "");

  slice.entitlements.set("application-identifier",
                         plist::makeString("PREFIX9999.org.example.b"));
  CHECK_EQ(check(profile, macho::PlatformMacCatalyst, slice),
           "arm64: the application-identifier entitlement is not "
           "PREFIX9999.org.example.a\n");
}

TEST("code without a profile") {
  const auto run = [](uint32_t platform, const profile::SignedSlice &slice,
                      bool bundle) {
    return join(
        profile::checkWithoutProfile(getRules(platform), {slice}, bundle));
  };

  profile::SignedSlice plain = makeSlice("", "");
  profile::SignedSlice restricted =
      makeSlice("com.apple.application-identifier", "x");
  restricted.entitlements.set("aps-environment",
                              plist::makeString("production"));

  CHECK_EQ(run(macho::PlatformIOSSimulator, restricted, true), "");
  CHECK_CONTAINS(run(macho::PlatformIOS, plain, true), "App Store");
  CHECK_EQ(run(macho::PlatformIOS, plain, false), "");
  CHECK_CONTAINS(run(macho::PlatformIOS, restricted, false),
                 "a single program cannot have");
  CHECK_EQ(run(macho::PlatformMacOS, plain, true), "");
  CHECK_CONTAINS(run(macho::PlatformMacOS, restricted, true),
                 "the bundle has none");
}

TEST("an App Clip and its app name each other") {
  const profile::PlatformRules &rules = getRules(macho::PlatformIOS);
  const profile::SignedSlice app =
      makeSlice("application-identifier", "P.a");
  profile::SignedSlice clip = makeSlice("application-identifier", "P.a.Clip");
  clip.entitlements.set("com.apple.developer.parent-application-identifiers",
                        strings({"P.a"}));
  CHECK_EQ(join(profile::checkAppClip(rules, {app}, {clip})), "");

  profile::SignedSlice named = app;
  named.entitlements.set(
      "com.apple.developer.associated-appclip-app-identifiers",
      strings({"P.a.Clip"}));
  CHECK_EQ(join(profile::checkAppClip(rules, {named}, {clip})), "");

  named.entitlements.set(
      "com.apple.developer.associated-appclip-app-identifiers",
      strings({"P.a.Other"}));
  CHECK_CONTAINS(join(profile::checkAppClip(rules, {named}, {clip})),
                 "does not name P.a.Clip");

  for (const plist::Value &parents :
       {strings({"P.b"}), strings({"P.a", "P.a"}), strings({})}) {
    clip.entitlements.set("com.apple.developer.parent-application-identifiers",
                          parents);
    CHECK_CONTAINS(join(profile::checkAppClip(rules, {app}, {clip})),
                   "does not name P.a and nothing else");
  }
}
