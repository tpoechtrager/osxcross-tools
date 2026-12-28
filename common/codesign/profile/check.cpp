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

#include <algorithm>

#include "common/base/macho/macho.h"
#include "common/codesign/profile/match.h"

namespace profile {
namespace {

const char *const AppIDKeys[] = {"application-identifier",
                                 "com.apple.application-identifier"};

const char *const ParentKey =
    "com.apple.developer.parent-application-identifiers";
const char *const ClipsKey =
    "com.apple.developer.associated-appclip-app-identifiers";

const PlatformRules Rules[] = {
    {macho::PlatformMacOS, false, true, false, "macosx"},
    {macho::PlatformMacCatalyst, false, true, true, "macosx"},
    {macho::PlatformIOS, false, false, false, "iphoneos"},
    {macho::PlatformTVOS, false, false, false, "appletvos"},
    {macho::PlatformWatchOS, false, false, false, "watchos"},
    {macho::PlatformVisionOS, false, false, false, "xros"},
    {macho::PlatformIOSSimulator, true, false, false, nullptr},
    {macho::PlatformTVOSSimulator, true, false, false, nullptr},
    {macho::PlatformWatchOSSimulator, true, false, false, nullptr},
    {macho::PlatformVisionOSSimulator, true, false, false, nullptr},
};

// The keys that may have the application identifier on the platform.
std::vector<std::string> getAppIDKeys(const PlatformRules &rules) {
  if (rules.catalyst)
    return {AppIDKeys[0], AppIDKeys[1]};

  return {getAppIDKey(rules.macOS)};
}

bool isAppIDKey(const std::string &key) {
  return key == AppIDKeys[0] || key == AppIDKeys[1];
}

// The application identifier that the profile authorizes for 'key', or its
// only one.
const plist::Value &getProfileAppID(const Profile &profile,
                                    const std::string &key) {
  const plist::Value &value = profile.entitlements[key.c_str()];
  return value.isString()
             ? value
             : profile.entitlements[AppIDKeys[key == AppIDKeys[0] ? 1 : 0]];
}

bool hasRestricted(const PlatformRules &rules, const SignedSlice &slice) {
  const plist::Value &entitlements = slice.entitlements;

  for (size_t i = 0; i < entitlements.size(); ++i) {
    if (needsProfile(entitlements.keys[i], entitlements.values[i], rules.macOS,
                     slice.teamID))
      return true;
  }

  return false;
}

// The expected identifier and the signed ones of one architecture.
void checkAppID(const Profile &profile, const PlatformRules &rules,
                const std::string &expected, const SignedSlice &slice,
                std::vector<std::string> &problems) {
  bool found = false;

  for (const std::string &key : getAppIDKeys(rules)) {
    const plist::Value &value = slice.entitlements[key.c_str()];

    if (value.type == plist::Value::NONE)
      continue;

    found = true;
    const plist::Value &allowed = getProfileAppID(profile, key);

    if (!value.isString() || value.string != expected)
      problems.push_back(slice.arch + ": the " + key + " entitlement is not " +
                         expected);
    else if (!allowed.isString() ||
             !matchesPattern(allowed.string, value.string))
      problems.push_back(slice.arch + ": the profile does not cover the " +
                         key + " entitlement");
  }

  if (!found && !rules.macOS)
    problems.push_back(slice.arch + ": the signature has no " +
                       getAppIDKey(false) + " entitlement");
}

} // unnamed namespace

const PlatformRules *getPlatformRules(uint32_t platform) {
  for (const PlatformRules &rules : Rules) {
    if (rules.platform == platform)
      return &rules;
  }

  return nullptr;
}

const char *getProfilePath(const PlatformRules &rules) {
  return rules.macOS ? "Contents/embedded.provisionprofile"
                     : "embedded.mobileprovision";
}

bool getCodeRules(const std::vector<macho::Image> &images,
                  const PlatformRules *&rules, std::string &error) {
  rules = nullptr;

  for (const macho::Image &image : images) {
    const std::vector<uint32_t> platforms = macho::getTargetPlatforms(image);

    if (platforms.empty()) {
      error = "the program does not name its platform";
      return false;
    }

    for (uint32_t platform : platforms) {
      const PlatformRules *found = getPlatformRules(platform);

      if (!found) {
        error = "unknown platform " + macho::getPlatformName(platform);
        return false;
      }

      if (!rules || rules == found) {
        rules = found;
      } else if (rules->macOS && found->macOS) {
        rules = getPlatformRules(macho::PlatformMacCatalyst);
      } else {
        error = "the program is for " +
                macho::getPlatformName(rules->platform) + " and for " +
                macho::getPlatformName(found->platform);
        return false;
      }
    }
  }

  if (!rules) {
    error = "the program does not name its platform";
    return false;
  }

  return true;
}

std::vector<std::string> checkProfile(const Profile &profile,
                                      const PlatformRules &rules,
                                      const std::string &bundleID,
                                      const std::vector<SignedSlice> &slices,
                                      int64_t now) {
  std::vector<std::string> problems;
  const std::string name = "the profile \"" + profile.name + "\"";

  if (profile.expires <= now)
    problems.push_back(name + " has expired");

  if (!rules.sdkPlatform || !matchesPlatform(profile, rules.sdkPlatform))
    problems.push_back(name + " is not one for " +
                       macho::getPlatformName(rules.platform));

  std::string prefix, expected;

  if (!getAppPrefix(profile, prefix))
    problems.push_back(name + " has no application identifier");
  else if (bundleID.empty())
    problems.push_back("the signature does not seal a CFBundleIdentifier");
  else
    expected = prefix + "." + bundleID;

  if (!expected.empty() && !matchesBundleIdentifier(profile, bundleID))
    problems.push_back(name + " does not cover " + expected);

  for (const SignedSlice &slice : slices) {
    const std::string at = slice.arch + ": ";

    if (slice.certificate.empty()) {
      problems.push_back(at + "an ad hoc signature cannot use a profile");
    } else {
      if (std::find(profile.certificates.begin(), profile.certificates.end(),
                    slice.certificate) == profile.certificates.end())
        problems.push_back(at + name +
                           " does not include the signing certificate");

      if (std::find(profile.teams.begin(), profile.teams.end(),
                    slice.teamID) == profile.teams.end())
        problems.push_back(at + name + " is not one of the team " +
                           (slice.teamID.empty() ? "(none)" : slice.teamID));
    }

    if (!expected.empty())
      checkAppID(profile, rules, expected, slice, problems);

    const plist::Value &entitlements = slice.entitlements;

    for (size_t i = 0; i < entitlements.size(); ++i) {
      const std::string &key = entitlements.keys[i];
      std::string error;

      // checkAppID() has compared these exactly.
      if (!isAppIDKey(key) &&
          !checkEntitlement(profile, key, entitlements.values[i], rules.macOS,
                            slice.teamID, error))
        problems.push_back(at + error);
    }
  }

  return problems;
}

std::vector<std::string>
checkWithoutProfile(const PlatformRules &rules,
                    const std::vector<SignedSlice> &slices, bool bundle) {
  std::vector<std::string> problems;

  if (rules.simulator)
    return problems;

  if (bundle && !rules.macOS) {
    problems.push_back("the bundle has no provisioning profile (apps from the "
                       "App Store have none, because Apple signs them again)");
    return problems;
  }

  for (const SignedSlice &slice : slices) {
    const bool needed = rules.macOS ? hasRestricted(rules, slice)
                                    : slice.entitlements.size() > 0;

    if (needed)
      problems.push_back(
          slice.arch +
          (bundle ? ": the entitlements need a provisioning profile, and the "
                    "bundle has none"
                  : ": the entitlements need a provisioning profile, which a "
                    "single program cannot have"));
  }

  return problems;
}

std::string getSignedAppID(const PlatformRules &rules,
                           const std::vector<SignedSlice> &slices) {
  for (const SignedSlice &slice : slices) {
    for (const std::string &key : getAppIDKeys(rules)) {
      const plist::Value &value = slice.entitlements[key.c_str()];

      if (value.isString())
        return value.string;
    }
  }

  return std::string();
}

std::vector<std::string> checkAppClip(const PlatformRules &rules,
                                      const std::vector<SignedSlice> &app,
                                      const std::vector<SignedSlice> &clip) {
  std::vector<std::string> problems;
  const std::string appID = getSignedAppID(rules, app);
  const std::string clipID = getSignedAppID(rules, clip);

  for (const SignedSlice &slice : clip) {
    const plist::Value &parents = slice.entitlements[ParentKey];

    if (!parents.isArray() || parents.values.size() != 1 ||
        !parents.values[0].isString() || parents.values[0].string != appID)
      problems.push_back(slice.arch + ": the " + ParentKey +
                         " entitlement does not name " + appID +
                         " and nothing else");
  }

  for (const SignedSlice &slice : app) {
    const plist::Value &clips = slice.entitlements[ClipsKey];

    if (clips.type == plist::Value::NONE)
      continue;

    if (!clips.isArray() ||
        std::none_of(clips.values.begin(), clips.values.end(),
                     [&](const plist::Value &value) {
                       return value.isString() && value.string == clipID;
                     }))
      problems.push_back(slice.arch + ": the " + ClipsKey +
                         " entitlement of the app does not name " + clipID);
  }

  return problems;
}

} // namespace profile
