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

#include "signing/profile-store.h"

#include <algorithm>
#include <functional>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/codesign/profile/match.h"

namespace signing {

namespace {

bool isProfileName(const std::string &name) {
  return util::endsWith(name, ".mobileprovision") ||
         util::endsWith(name, ".provisionprofile");
}

void loadFile(const std::string &path, const profile::TrustSettings &trust,
              int64_t now, ProfileStore &store) {
  util::Bytes data;
  std::string error;
  profile::Profile read;

  if (!util::readRegularFile(path, data, profile::MaxSize,
                             /*followLinks=*/true))
    store.rejected.push_back(path +
                             ": not a regular file of at most 4 MiB");
  else if (profile::read(data, trust, now, read, error))
    store.profiles.push_back(read);
  else
    store.rejected.push_back(path + ": " + error);
}

// The profiles of a directory, not those of its subdirectories.
bool loadDirectory(const std::string &path,
                   const profile::TrustSettings &trust, int64_t now,
                   ProfileStore &store) {
  std::vector<std::string> names;

  if (!util::listDirectory(path, names))
    return false;

  for (const std::string &name : names) {
    if (isProfileName(name))
      loadFile(util::joinPath(path, name), trust, now, store);
  }

  return true;
}

// The reason why the profile does not fit the request, empty if it does.
std::string checkProfile(const profile::Profile &candidate,
                         const ProfileRequest &request) {
  if (request.now >= candidate.expires)
    return "has expired";

  if (!profile::matchesPlatform(candidate, request.sdkPlatform))
    return "is not for this platform";

  if (!request.team.empty() &&
      std::find(candidate.teams.begin(), candidate.teams.end(),
                request.team) == candidate.teams.end())
    return "is of another team than " + request.team;

  if (!profile::matchesBundleIdentifier(candidate, request.bundleID))
    return "does not match the bundle identifier " + request.bundleID;

  return std::string();
}

// Newer first; of two made at the same time, the smaller UUID.
bool isPreferred(const profile::Profile &a, const profile::Profile &b) {
  return a.created != b.created ? a.created > b.created : a.uuid < b.uuid;
}

// The profiles that 'named' selects and that fit, the preferred one first.
// 'reason' is why the preferred of the others that it selects was left out.
std::vector<profile::Profile>
collectProfiles(const ProfileStore &store, const ProfileRequest &request,
                const std::function<bool(const profile::Profile &)> &named,
                std::string &reason) {
  std::vector<profile::Profile> found;
  const profile::Profile *rejected = nullptr;

  for (const profile::Profile &candidate : store.profiles) {
    if (!named(candidate))
      continue;

    const std::string problem = checkProfile(candidate, request);

    if (problem.empty()) {
      found.push_back(candidate);
    } else if (!rejected || isPreferred(candidate, *rejected)) {
      rejected = &candidate;
      reason = problem;
    }
  }

  std::sort(found.begin(), found.end(), isPreferred);
  return found;
}

std::string listRejected(const ProfileStore &store) {
  std::string text;

  for (const std::string &rejected : store.rejected)
    text += "\n" + rejected;

  return text;
}

// The profiles that one of the two settings names.
std::vector<profile::Profile> findNamed(const ProfileStore &store,
                                        const ProfileRequest &request,
                                        const std::string &setting,
                                        const std::string &value,
                                        std::string &error) {
  ProfileRequest wanted = request;
  std::string name = value;
  const bool isSpecifier = setting == "PROVISIONING_PROFILE_SPECIFIER";
  const std::string team =
      isSpecifier ? getSpecifierTeam(value) : std::string();

  if (!team.empty()) {
    wanted.team = team;
    name.erase(0, team.size() + 1);
  }

  const std::string lower = util::asciiLower(name);
  std::string reason;
  const std::vector<profile::Profile> found = collectProfiles(
      store, wanted,
      [&](const profile::Profile &candidate) {
        return util::asciiLower(candidate.uuid) == lower ||
               (isSpecifier && candidate.name == name);
      },
      reason);

  if (found.empty())
    error = reason.empty()
                ? "No installed provisioning profile matches " + setting +
                      " '" + value + "'." + listRejected(store)
                : "Provisioning profile '" + value + "' " + reason + ".";

  return found;
}

} // unnamed namespace

std::vector<std::string> getDefaultProfileDirectories() {
  std::vector<std::string> dirs;
  const std::string config = platform::getConfigDirectory();
  std::string home;

  if (!config.empty())
    dirs.push_back(
        util::joinPath(config, "osxcross/provisioning-profiles"));

  if (platform::getEnvironment("HOME", home) && !home.empty()) {
    dirs.push_back(util::joinPath(
        home, "Library/Developer/Xcode/UserData/Provisioning Profiles"));
    dirs.push_back(util::joinPath(
        home, "Library/MobileDevice/Provisioning Profiles"));
  }

  return dirs;
}

std::vector<std::string>
getNamedProfilePaths(const std::vector<std::string> &options) {
  std::vector<std::string> paths = options;
  std::string value;

  if (platform::getEnvironment(
          "OSXCROSS_TOOLS_XC_PROJECT_BUILD_PROVISIONING_PROFILES", value)) {
    size_t start = 0;

    while (start <= value.size()) {
      const size_t end = std::min(value.find(':', start), value.size());

      if (end > start)
        paths.push_back(value.substr(start, end - start));

      start = end + 1;
    }
  }

  return paths;
}

bool loadProfiles(const std::vector<std::string> &named,
                  const std::vector<std::string> &defaults,
                  const profile::TrustSettings &trust, int64_t now,
                  ProfileStore &store, std::string &error) {
  for (const std::string &path : named) {
    if (util::isDirectory(path)) {
      if (!loadDirectory(path, trust, now, store)) {
        error = "unable to read the directory " + path;
        return false;
      }
    } else if (util::isRegularFile(path)) {
      loadFile(path, trust, now, store);
    } else {
      error = path + ": no such provisioning profile or directory";
      return false;
    }
  }

  for (const std::string &dir : defaults) {
    if (util::isDirectory(dir))
      loadDirectory(dir, trust, now, store);
  }

  return true;
}

std::string getSpecifierTeam(const std::string &specifier) {
  // Xcode writes "TEAM/name" for a profile that its account manages.
  return specifier.find('/') == 10 ? specifier.substr(0, 10) : std::string();
}

ProfileResult findProfiles(const ProfileStore &store,
                           const ProfileRequest &request,
                           std::vector<profile::Profile> &candidates,
                           std::string &error) {
  error.clear();
  candidates.clear();
  const std::string team = getSpecifierTeam(request.specifier);

  if (!team.empty() && !request.team.empty() && team != request.team) {
    error = "PROVISIONING_PROFILE_SPECIFIER names the team " + team +
            ", but DEVELOPMENT_TEAM is " + request.team + ".";
    return PROFILE_ERROR;
  }

  if (!request.specifier.empty()) {
    candidates = findNamed(store, request, "PROVISIONING_PROFILE_SPECIFIER",
                           request.specifier, error);

    if (candidates.empty())
      return PROFILE_ERROR;
  }

  if (!request.uuid.empty()) {
    std::vector<profile::Profile> byUUID = findNamed(
        store, request, "PROVISIONING_PROFILE", request.uuid, error);

    if (byUUID.empty())
      return PROFILE_ERROR;

    if (!request.specifier.empty()) {
      const std::string uuid = byUUID.front().uuid;

      if (std::none_of(candidates.begin(), candidates.end(),
                       [&](const profile::Profile &profile) {
                         return profile.uuid == uuid;
                       })) {
        error = "PROVISIONING_PROFILE_SPECIFIER '" + request.specifier +
                "' and PROVISIONING_PROFILE '" + request.uuid +
                "' name different provisioning profiles.";
        return PROFILE_ERROR;
      }
    }

    candidates = byUUID;
  }

  if (request.specifier.empty() && request.uuid.empty()) {
    std::string reason;
    candidates = collectProfiles(
        store, request, [](const profile::Profile &) { return true; },
        reason);
  }

  return candidates.empty() ? PROFILE_NONE : PROFILE_FOUND;
}

ProfileResult selectProfile(const ProfileStore &store,
                            const ProfileRequest &request,
                            profile::Profile &selected, std::string &error) {
  std::vector<profile::Profile> candidates;
  const ProfileResult result =
      findProfiles(store, request, candidates, error);

  if (result == PROFILE_FOUND)
    selected = candidates.front();

  return result;
}

} // namespace signing
