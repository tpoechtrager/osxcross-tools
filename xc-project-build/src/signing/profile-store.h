/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#ifndef OSXCROSS_XC_PROJECT_BUILD_SIGNING_PROFILE_STORE_H
#define OSXCROSS_XC_PROJECT_BUILD_SIGNING_PROFILE_STORE_H

// The provisioning profiles of this machine and the one that a target gets.

#include <cstdint>
#include <string>
#include <vector>

#include "common/codesign/profile/profile.h"

namespace signing {

// The directories that are searched besides those that are named: that of
// this tool, $XDG_CONFIG_HOME/osxcross/provisioning-profiles, and the two of
// Xcode below ~/Library.
std::vector<std::string> getDefaultProfileDirectories();

// The named paths: `options` (files or directories) and those of
// OSXCROSS_TOOLS_XC_PROJECT_BUILD_PROVISIONING_PROFILES, separated by ':'.
std::vector<std::string>
getNamedProfilePaths(const std::vector<std::string> &options);

struct ProfileStore {
  std::vector<profile::Profile> profiles;
  // "<path>: <reason>" of each file that is not a usable profile.
  std::vector<std::string> rejected;
};

// Reads the .mobileprovision and .provisionprofile files of the named paths
// and of the default directories. A named path that does not exist is an
// error; a missing default directory is not.
bool loadProfiles(const std::vector<std::string> &named,
                  const std::vector<std::string> &defaults,
                  const profile::TrustSettings &trust, int64_t now,
                  ProfileStore &store, std::string &error);

struct ProfileRequest {
  ProfileRequest() : now(0) {}

  std::string specifier; // PROVISIONING_PROFILE_SPECIFIER, "[TEAM/]name"
  std::string uuid;      // PROVISIONING_PROFILE
  std::string sdkPlatform; // "iphoneos", "macosx", ...
  std::string bundleID;
  std::string team; // DEVELOPMENT_TEAM; empty matches every team
  int64_t now;
};

enum ProfileResult {
  PROFILE_FOUND,
  // Without a specifier and UUID, no profile is suitable.
  PROFILE_NONE,
  // The named profile is missing or not suitable, or the names disagree.
  PROFILE_ERROR
};

// The team that the specifier "TEAM/name" names, else empty.
std::string getSpecifierTeam(const std::string &specifier);

// The profiles for the platform, team and bundle identifier that have not
// expired (and, with a specifier or UUID, have that name or UUID; with both,
// both), the one made last first, then the smallest UUID first. A specifier
// that names another team than the request is an error.
ProfileResult findProfiles(const ProfileStore &store,
                           const ProfileRequest &request,
                           std::vector<profile::Profile> &candidates,
                           std::string &error);

// The first one of findProfiles().
ProfileResult selectProfile(const ProfileStore &store,
                            const ProfileRequest &request,
                            profile::Profile &selected, std::string &error);

} // namespace signing

#endif // OSXCROSS_XC_PROJECT_BUILD_SIGNING_PROFILE_STORE_H
