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

#include "signing/entitlements.h"

#include <algorithm>

#include "common/codesign/profile/match.h"

namespace signing {

namespace {

bool has(const plist::Value &dictionary, const char *key) {
  return dictionary[key].type != plist::Value::NONE;
}

// get-task-allow lets a debugger attach to an app; on the platforms other
// than macOS, it replaces the entitlement of the hardened runtime.
void setGetTaskAllow(const profile::Profile &profile,
                     const ProfileEntitlements &options,
                     const plist::Value &source, plist::Value &value) {
  const char *const key = "get-task-allow";
  const char *const macKey = "com.apple.security.get-task-allow";

  if (!has(source, macKey))
    value.remove(macKey);

  if (has(source, key)) {
    if (options.postprocessing && !options.keepGetTaskAllow &&
        source[key].type == plist::Value::BOOLEAN && source[key].boolean)
      value.remove(key);

    return;
  }

  const plist::Value &allowed = profile.entitlements[key];

  if (!options.injectBase || allowed.type != plist::Value::BOOLEAN)
    return;

  // A product to install loses the right, unless the project keeps it.
  if (!allowed.boolean || !options.postprocessing || options.keepGetTaskAllow)
    value.set(key, allowed);
}

} // unnamed namespace

bool addProfileEntitlements(const profile::Profile &profile,
                            const ProfileEntitlements &options,
                            const plist::Value &source, plist::Value &value,
                            std::string &error) {
  std::string prefix;

  if (!profile::getAppPrefix(profile, prefix)) {
    error = "Provisioning profile '" + profile.name +
            "' has no application identifier.";
    return false;
  }

  const char *const appKey = profile::getAppIDKey(options.macOS);
  const std::string appID = prefix + "." + options.bundleID;

  if (has(value, appKey) &&
      (value[appKey].type != plist::Value::STRING ||
       value[appKey].string != appID)) {
    error = std::string("The entitlement ") + appKey + " is not '" + appID +
            "', the identifier of the product with the prefix of the "
            "provisioning profile.";
    return false;
  }

  value.set(appKey, plist::makeString(appID));
  const std::string team =
      !options.team.empty() || profile.teams.empty() ? options.team
                                                     : profile.teams.front();
  const char *const teamKey = "com.apple.developer.team-identifier";

  if (!has(value, teamKey) && !team.empty())
    value.set(teamKey, plist::makeString(team));

  if (!options.macOS)
    setGetTaskAllow(profile, options, source, value);

  return profile::checkEntitlements(profile, value, options.macOS, team,
                                    error);
}

bool getExportEntitlements(const profile::Profile *profile,
                           const ExportEntitlements &options,
                           const plist::Value &source, plist::Value &value,
                           std::string &error) {
  const char *const macDebugging = "com.apple.security.get-task-allow";
  value = source;

  if (!options.macOS || !options.debugging)
    value.remove(macDebugging);

  if (!profile) {
    for (size_t i = 0; i < value.size(); ++i) {
      if (!options.macOS ||
          profile::needsProfile(value.keys[i], value.values[i], true,
                                options.team)) {
        error = "The entitlement " + value.keys[i] +
                " requires a provisioning profile.";
        return false;
      }
    }

    return true;
  }

  std::string prefix;

  if (!profile::getAppPrefix(*profile, prefix)) {
    error = "Provisioning profile '" + profile->name +
            "' has no application identifier.";
    return false;
  }

  const char *const appKey = profile::getAppIDKey(options.macOS);
  const std::string appID = prefix + "." + options.bundleID;

  if (has(source, appKey) &&
      (source[appKey].type != plist::Value::STRING ||
       source[appKey].string != appID)) {
    error = "The application identifier of the archive is '" +
            source[appKey].string + "', not '" + appID +
            "' as with the provisioning profile '" + profile->name +
            "'. The prefix and the bundle identifier cannot change.";
    return false;
  }

  value.set(appKey, plist::makeString(appID));
  value.set("com.apple.developer.team-identifier",
            plist::makeString(options.team));

  if (!options.macOS) {
    const plist::Value &allowed = profile->entitlements["get-task-allow"];

    if (!options.debugging) {
      value.remove("get-task-allow");

      if (allowed.type == plist::Value::BOOLEAN)
        value.set("get-task-allow", plist::makeBoolean(false));
    } else if (!has(source, "get-task-allow") &&
               allowed.type == plist::Value::BOOLEAN) {
      value.set("get-task-allow", allowed);
    }
  }

  // Push notifications follow the environment of the profile.
  for (const char *key :
       {"aps-environment", "com.apple.developer.aps-environment"}) {
    if (has(source, key) && has(profile->entitlements, key))
      value.set(key, profile->entitlements[key]);
  }

  const std::string iCloud = "com.apple.developer.icloud-";
  const std::string environment = iCloud + "container-environment";

  if (has(source, environment.c_str()) ||
      has(source, (iCloud + "container-identifiers").c_str()) ||
      has(source, (iCloud + "services").c_str()))
    value.set(environment,
              plist::makeString(!options.iCloudEnvironment.empty()
                                    ? options.iCloudEnvironment
                                : options.debugging ? "Development"
                                                    : "Production"));

  if (!options.debugging)
    value.remove(iCloud + "container-development-container-identifiers");

  const char *const beta = "beta-reports-active";

  if (options.appStore && has(profile->entitlements, beta))
    value.set(beta, profile->entitlements[beta]);

  return profile::checkEntitlements(*profile, value, options.macOS,
                                    options.team, error);
}

} // namespace signing
