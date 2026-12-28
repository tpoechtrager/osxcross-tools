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

#ifndef OSXCROSS_COMMON_CODESIGN_PROFILE_MATCH_H
#define OSXCROSS_COMMON_CODESIGN_PROFILE_MATCH_H

// What a provisioning profile covers: platforms, application identifiers and
// entitlements. A profile authorizes; the signature has the concrete values,
// so a '*' is a wildcard only in the profile.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/codesign/profile/profile.h"

namespace profile {

// Whether the profile is for an SDK platform: "iphoneos", "appletvos",
// "watchos", "xros" or "macosx" (also for Mac Catalyst).
bool matchesPlatform(const Profile &profile, const std::string &sdkPlatform);

// "application-identifier", on macOS "com.apple.application-identifier".
const char *getAppIDKey(bool macOS);

// The prefix of the application identifier that the profile authorizes, which
// is one of Profile::prefixes. False if it has no such identifier.
bool getAppPrefix(const Profile &profile, std::string &prefix);

// Whether 'pattern' of a profile covers 'value': the same string, or a
// pattern ending in ".*" (or "*" alone) whose part before the '*' starts the
// value, with something after it.
bool matchesPattern(const std::string &pattern, const std::string &value);

// Whether the profile's application identifier covers <prefix>.<bundleID>.
bool matchesBundleIdentifier(const Profile &profile,
                             const std::string &bundleID);

// Whether a signature with this entitlement needs a profile. On the other
// platforms every entitlement does. On macOS, those of the sandbox and the
// hardened runtime do not, nor do app groups of the form "<team>.<name>"
// without a wildcard or variable, and the application identifier. Unknown
// keys do.
bool needsProfile(const std::string &key, const plist::Value &value,
                  bool macOS, const std::string &team);

// Whether the profile authorizes the entitlement. False with the text of
// Xcode's error.
bool checkEntitlement(const Profile &profile, const std::string &key,
                      const plist::Value &value, bool macOS,
                      const std::string &team, std::string &error);

// checkEntitlement() for every member of a dictionary.
bool checkEntitlements(const Profile &profile, const plist::Value &entitlements,
                       bool macOS, const std::string &team,
                       std::string &error);

// Whether two profiles with these devices have one in common. The case of
// the identifiers does not matter.
bool shareDevice(const std::vector<std::string> &a,
                 const std::vector<std::string> &b);

// The devices of 'a' that are also in 'b'.
std::vector<std::string> getSharedDevices(const std::vector<std::string> &a,
                                          const std::vector<std::string> &b);

} // namespace profile

#endif // OSXCROSS_COMMON_CODESIGN_PROFILE_MATCH_H
