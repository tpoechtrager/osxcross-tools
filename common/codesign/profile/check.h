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

#ifndef OSXCROSS_COMMON_CODESIGN_PROFILE_CHECK_H
#define OSXCROSS_COMMON_CODESIGN_PROFILE_CHECK_H

// Whether signed code fits the provisioning profile of its bundle, from the
// facts that the caller has read from a verified signature. Nothing here
// reads files. The problems of one architecture start with its name.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/macho/image.h"
#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/codesign/profile/profile.h"

namespace profile {

// What the platform of a Mach-O file says about the profile of its bundle.
struct PlatformRules {
  uint32_t platform; // macho::Platform*
  bool simulator;    // needs no profile
  bool macOS;        // layout and entitlement rules of macOS
  bool catalyst;     // may have the application identifier under both keys
  // For matchesPlatform(); nullptr for simulators.
  const char *sdkPlatform;
};

// nullptr for a platform that is not in the table.
const PlatformRules *getPlatformRules(uint32_t platform);

// The place of the profile, relative to the bundle.
const char *getProfilePath(const PlatformRules &rules);

// The rules for code with these architectures. False with an error if one of
// them has no platform or an unknown one, or if they do not agree. macOS and
// Mac Catalyst together, as in zippered files, count as Mac Catalyst.
bool getCodeRules(const std::vector<macho::Image> &images,
                  const PlatformRules *&rules, std::string &error);

// One architecture of signed code.
struct SignedSlice {
  std::string arch;
  // The DER of the certificate that signed it; empty for an ad hoc one.
  util::Bytes certificate;
  std::string teamID;
  plist::Value entitlements; // a dictionary
};

// The problems of a bundle with a profile. 'bundleID' is the
// CFBundleIdentifier of the sealed Info.plist.
std::vector<std::string> checkProfile(const Profile &profile,
                                      const PlatformRules &rules,
                                      const std::string &bundleID,
                                      const std::vector<SignedSlice> &slices,
                                      int64_t now);

// The problems of code without a profile. 'bundle' is false for a single
// program, which cannot have one.
std::vector<std::string>
checkWithoutProfile(const PlatformRules &rules,
                    const std::vector<SignedSlice> &slices, bool bundle);

// The application identifier in the entitlements, empty if there is none.
std::string getSignedAppID(const PlatformRules &rules,
                           const std::vector<SignedSlice> &slices);

// The problems of the pair of an app and its App Clip in the entitlements:
// the clip names the app as its one parent, and the app, if it names App
// Clips at all, names this one.
std::vector<std::string> checkAppClip(const PlatformRules &rules,
                                      const std::vector<SignedSlice> &app,
                                      const std::vector<SignedSlice> &clip);

} // namespace profile

#endif // OSXCROSS_COMMON_CODESIGN_PROFILE_CHECK_H
