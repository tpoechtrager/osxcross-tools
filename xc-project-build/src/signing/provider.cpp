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

#include "signing/provider.h"

#include "common/codesign/profile/match.h"
#include "signing/identity.h"

namespace signing {

namespace {

bool needsProfile(const TargetRequest &request) {
  if (!request.macOS)
    return true;

  const std::string team = request.table->get("DEVELOPMENT_TEAM");

  for (size_t i = 0; i < request.entitlements.size(); ++i) {
    if (profile::needsProfile(request.entitlements.keys[i],
                              request.entitlements.values[i], true, team))
      return true;
  }

  return false;
}

} // unnamed namespace

Provider::Provider(const std::vector<std::string> &namedPaths,
                   const profile::TrustSettings &profileTrust, int64_t time,
                   bool resolve)
    : named(namedPaths), trust(profileTrust), now(time),
      resolveIdentities(resolve), loaded(false) {}

TargetProfile Provider::resolve(const TargetRequest &request) {
  const settings::Table &table = *request.table;
  TargetProfile result;
  result.identity = request.identity;

  ProfileRequest wanted;
  wanted.specifier = table.get("PROVISIONING_PROFILE_SPECIFIER");
  wanted.uuid = table.get("PROVISIONING_PROFILE");
  wanted.sdkPlatform = table.get("PLATFORM_NAME");
  wanted.bundleID = request.bundleID;
  wanted.team = table.get("DEVELOPMENT_TEAM");
  wanted.now = now;
  const bool isNamed = !wanted.specifier.empty() || !wanted.uuid.empty();
  const bool required = table.isYes("PROVISIONING_PROFILE_REQUIRED");

  if (!isNamed && !required && !needsProfile(request))
    return result;

  ProfileResult selected = PROFILE_NONE;

  if (isNamed || table.get("CODE_SIGN_STYLE") != "Manual") {
    if (!loaded) {
      loaded = true;
      loadProfiles(named, getDefaultProfileDirectories(), trust, now, store,
                   loadError);
    }

    if (!loadError.empty()) {
      result.error = loadError;
      return result;
    }

    selected = selectProfile(store, wanted, result.profile, result.error);
  }

  if (selected == PROFILE_ERROR)
    return result;

  if (selected == PROFILE_NONE) {
    const std::string missing = "no provisioning profile for bundle "
                                "identifier '" +
                                request.bundleID + "'";

    if (required) {
      result.error = "\"" + request.target +
                     "\" requires a provisioning profile: " + missing +
                     " was found.";

      for (const std::string &rejected : store.rejected)
        result.error += "\n" + rejected;
    } else {
      result.warning = "warning: " + missing +
                       " was found, the product is signed without one";
    }

    return result;
  }

  result.found = true;

  if (resolveIdentities) {
    IdentityRequest identity;
    identity.selector = request.identity;
    identity.keychains = request.keychains;
    identity.profile = &result.profile;
    identity.macOS = request.macOS;

    if (!resolveIdentity(identity, result.identity, result.error))
      result.found = false;
  }

  return result;
}

} // namespace signing
