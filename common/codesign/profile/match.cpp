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

#include <algorithm>
#include <iterator>

#include "common/base/util/text.h"

namespace profile {
namespace {

bool startsWith(const std::string &text, const std::string &start) {
  return text.compare(0, start.size(), start) == 0;
}

// Keys of the App Sandbox and the hardened runtime that a signature may have
// without a profile (Apple's documentation of these capabilities). Those that
// end with '.' stand for all keys below them.
bool isUnrestrictedOnMacOS(const std::string &key) {
  static const char *const Keys[] = {
      "com.apple.security.app-sandbox",
      "com.apple.security.assets.",
      "com.apple.security.automation.apple-events",
      "com.apple.security.cs.",
      "com.apple.security.device.",
      "com.apple.security.files.",
      "com.apple.security.get-task-allow",
      "com.apple.security.hypervisor",
      "com.apple.security.inherit",
      "com.apple.security.network.",
      "com.apple.security.personal-information.",
      "com.apple.security.print",
      "com.apple.security.scripting-targets",
      "com.apple.security.smartcard",
      "com.apple.security.temporary-exception.",
      "com.apple.security.virtualization",
      "com.apple.application-identifier",
  };

  for (const char *entry : Keys) {
    const std::string name = entry;

    if (name[name.size() - 1] == '.' ? startsWith(key, name) : key == name)
      return true;
  }

  return false;
}

bool isEqual(const plist::Value &a, const plist::Value &b) {
  if (a.type != b.type || a.string != b.string || a.boolean != b.boolean ||
      a.values.size() != b.values.size())
    return false;

  for (size_t i = 0; i < a.values.size(); ++i) {
    const plist::Value &other =
        a.type == plist::Value::DICT ? b[a.keys[i].c_str()] : b.values[i];

    if (!isEqual(a.values[i], other))
      return false;
  }

  return true;
}

// Keys whose strings the profile may give as a component wildcard.
bool hasWildcards(const std::string &key) {
  return key == "keychain-access-groups" ||
         key == "com.apple.security.application-groups" ||
         key == "com.apple.developer.ubiquity-kvstore-identifier" ||
         key == "com.apple.developer.associated-domains" ||
         key == "com.apple.developer.icloud-services";
}

// Whether the string is covered by the profile's string or array.
bool isAuthorized(const std::string &key, const plist::Value &allowed,
                  const std::string &text) {
  const auto covers = [&](const plist::Value &pattern) {
    if (!pattern.isString())
      return false;

    return hasWildcards(key) ? matchesPattern(pattern.string, text)
                             : pattern.string == text;
  };

  if (allowed.isArray())
    return std::any_of(allowed.values.begin(), allowed.values.end(), covers);

  return covers(allowed);
}

bool isConcrete(const plist::Value &value) {
  return value.string.find('*') == std::string::npos &&
         value.string.find("$(") == std::string::npos &&
         std::all_of(value.values.begin(), value.values.end(), isConcrete);
}

// Keys whose value names an application or a group, which has to be concrete.
bool isIdentifierKey(const std::string &key) {
  return key == "application-identifier" ||
         key == "com.apple.application-identifier" ||
         key == "keychain-access-groups" ||
         key == "com.apple.security.application-groups";
}

// Keys whose value is a list, each element of which the profile must cover.
bool isListKey(const std::string &key) {
  static const char *const Keys[] = {
      "keychain-access-groups",
      "com.apple.security.application-groups",
      "com.apple.developer.associated-domains",
      "com.apple.developer.icloud-container-identifiers",
      "com.apple.developer.icloud-container-development-container-identifiers",
      "com.apple.developer.ubiquity-container-identifiers",
      "com.apple.developer.icloud-services",
      "com.apple.developer.in-app-payments",
      "com.apple.developer.networking.networkextension",
      "com.apple.developer.nfc.readersession.formats",
      "com.apple.developer.pass-type-identifiers",
      "com.apple.developer.applesignin",
  };

  return std::find(std::begin(Keys), std::end(Keys), key) != std::end(Keys);
}

// Keys whose profile value may be the list of the strings to choose one of.
bool isChoiceKey(const std::string &key) {
  return key == "com.apple.developer.icloud-container-environment";
}

// Capabilities with a boolean value, for which false grants nothing.
bool isBooleanCapability(const std::string &key) {
  static const char *const Keys[] = {
      "beta-reports-active",
      ("com.apple.developer.authentication-services.autofill-credential-"
       "provider"),
      "com.apple.developer.family-controls",
      "com.apple.developer.group-session",
      "com.apple.developer.healthkit",
      "com.apple.developer.healthkit.background-delivery",
      "com.apple.developer.homekit",
      "com.apple.developer.kernel.increased-memory-limit",
      "com.apple.developer.networking.HotspotConfiguration",
      "com.apple.developer.networking.multicast",
      "com.apple.developer.networking.multipath",
      "com.apple.developer.networking.wifi-info",
      "com.apple.developer.siri",
      "com.apple.developer.usernotifications.communication",
      "com.apple.developer.usernotifications.time-sensitive",
      "com.apple.developer.weatherkit",
      "com.apple.external-accessory.wireless-configuration",
      "com.apple.security.get-task-allow",
      "get-task-allow",
      "inter-app-audio",
  };

  return std::find(std::begin(Keys), std::end(Keys), key) != std::end(Keys);
}

bool isAllowedList(const std::string &key, const plist::Value &allowed,
                   const plist::Value &value) {
  if (!value.isArray())
    return false;

  // Apple's profiles give some lists as the string "*".
  if (allowed.isString())
    return hasWildcards(key) && allowed.string == "*" &&
           std::all_of(value.values.begin(), value.values.end(),
                       [](const plist::Value &element) {
                         return element.isString();
                       });

  return allowed.isArray() &&
         std::all_of(value.values.begin(), value.values.end(),
                     [&](const plist::Value &element) {
                       return element.isString() &&
                              isAuthorized(key, allowed, element.string);
                     });
}

bool isAllowedValue(const Profile &profile, const std::string &key,
                    const plist::Value &value, bool macOS,
                    const std::string &team) {
  const plist::Value &allowed = profile.entitlements[key.c_str()];

  // A false capability grants nothing.
  if (value.type == plist::Value::BOOLEAN && !value.boolean &&
      isBooleanCapability(key) &&
      (allowed.type == plist::Value::NONE ||
       allowed.type == plist::Value::BOOLEAN))
    return true;

  // The team of the signature, and one that the profile is of.
  if (key == "com.apple.developer.team-identifier")
    return value.isString() && (team.empty() || value.string == team) &&
           isAuthorized(key, allowed, value.string);

  // macOS also allows groups of the team that the profile does not list.
  if (key == "com.apple.security.application-groups") {
    return value.isArray() &&
           std::all_of(value.values.begin(), value.values.end(),
                       [&](const plist::Value &group) {
                         return group.isString() &&
                                ((macOS && !team.empty() &&
                                  startsWith(group.string, team + ".")) ||
                                 isAuthorized(key, allowed, group.string));
                       });
  }

  if (isListKey(key))
    return isAllowedList(key, allowed, value);

  if (isChoiceKey(key) ||
      key == "com.apple.developer.ubiquity-kvstore-identifier")
    return value.isString() && isAuthorized(key, allowed, value.string);

  return isEqual(value, allowed);
}

} // unnamed namespace

bool matchesPlatform(const Profile &profile, const std::string &sdkPlatform) {
  if (sdkPlatform == "iphoneos")
    return hasPlatform(profile, "iOS");

  if (sdkPlatform == "appletvos")
    return hasPlatform(profile, "tvOS");

  // Watch apps are also provisioned with profiles for iOS. The names of the
  // platforms are not confirmed with profiles of Apple.
  if (sdkPlatform == "watchos")
    return hasPlatform(profile, "watchOS") || hasPlatform(profile, "iOS");

  if (sdkPlatform == "xros")
    return hasPlatform(profile, "xrOS") || hasPlatform(profile, "visionOS");

  return sdkPlatform == "macosx" && hasPlatform(profile, "OSX");
}

const char *getAppIDKey(bool macOS) {
  return macOS ? "com.apple.application-identifier" : "application-identifier";
}

bool getAppPrefix(const Profile &profile, std::string &prefix) {
  const plist::Value *appID = &profile.entitlements["application-identifier"];

  if (!appID->isString())
    appID = &profile.entitlements["com.apple.application-identifier"];

  if (!appID->isString())
    return false;

  for (const std::string &candidate : profile.prefixes) {
    if (startsWith(appID->string, candidate + ".")) {
      prefix = candidate;
      return true;
    }
  }

  return false;
}

bool matchesPattern(const std::string &pattern, const std::string &value) {
  if (pattern == value)
    return true;

  const size_t size = pattern.size();

  if (size == 0 || pattern[size - 1] != '*' ||
      (size > 1 && pattern[size - 2] != '.'))
    return false;

  return value.size() >= size && value.compare(0, size - 1, pattern, 0,
                                               size - 1) == 0;
}

bool matchesBundleIdentifier(const Profile &profile,
                             const std::string &bundleID) {
  std::string prefix;

  if (bundleID.empty() || !getAppPrefix(profile, prefix))
    return false;

  const plist::Value *appID = &profile.entitlements["application-identifier"];

  if (!appID->isString())
    appID = &profile.entitlements["com.apple.application-identifier"];

  return matchesPattern(appID->string, prefix + "." + bundleID);
}

bool needsProfile(const std::string &key, const plist::Value &value,
                  bool macOS, const std::string &team) {
  if (!macOS)
    return true;

  if (key == "com.apple.security.application-groups") {
    return !value.isArray() || team.empty() ||
           !std::all_of(value.values.begin(), value.values.end(),
                        [&](const plist::Value &group) {
                          return isConcrete(group) &&
                                 startsWith(group.string, team + ".");
                        });
  }

  return !isUnrestrictedOnMacOS(key);
}

bool checkEntitlement(const Profile &profile, const std::string &key,
                      const plist::Value &value, bool macOS,
                      const std::string &team, std::string &error) {
  const bool present =
      profile.entitlements[key.c_str()].type != plist::Value::NONE;

  if (isIdentifierKey(key) && !isConcrete(value)) {
    error = "Provisioning profile \"" + profile.name + "\": the " + key +
            " entitlement has a wildcard or an unresolved variable.";
    return false;
  }

  // The application identifier has its own name on macOS.
  if (key == "application-identifier" ||
      key == "com.apple.application-identifier") {
    std::string prefix;
    const plist::Value &appID =
        profile.entitlements[getAppIDKey(macOS)].isString()
            ? profile.entitlements[getAppIDKey(macOS)]
            : profile.entitlements[getAppIDKey(!macOS)];

    if (value.isString() && appID.isString() &&
        matchesPattern(appID.string, value.string))
      return true;
  } else if (!needsProfile(key, value, macOS, team) ||
             isAllowedValue(profile, key, value, macOS, team)) {
    return true;
  }

  error = "Provisioning profile \"" + profile.name + "\" " +
          (present ? "doesn't match the entitlements file's value for the "
                   : "doesn't include the ") +
          key + " entitlement.";
  return false;
}

bool checkEntitlements(const Profile &profile, const plist::Value &entitlements,
                       bool macOS, const std::string &team,
                       std::string &error) {
  for (size_t i = 0; i < entitlements.size(); ++i) {
    if (!checkEntitlement(profile, entitlements.keys[i], entitlements.values[i],
                          macOS, team, error))
      return false;
  }

  return true;
}

bool shareDevice(const std::vector<std::string> &a,
                 const std::vector<std::string> &b) {
  return std::any_of(a.begin(), a.end(), [&](const std::string &device) {
    return std::any_of(b.begin(), b.end(), [&](const std::string &other) {
      return util::asciiLower(device) == util::asciiLower(other);
    });
  });
}

std::vector<std::string> getSharedDevices(const std::vector<std::string> &a,
                                          const std::vector<std::string> &b) {
  std::vector<std::string> shared;

  for (const std::string &device : a) {
    if (shareDevice({device}, b))
      shared.push_back(device);
  }

  return shared;
}

} // namespace profile
