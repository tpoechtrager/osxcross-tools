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

#include <algorithm>

#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/codesign/profile/match.h"
#include "common/crypto/x509/x509.h"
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

// The embedded profiles of a bundle and everything in it, without following
// links, by their path below it.
void findEmbedded(const std::string &dir, const std::string &below,
                  std::vector<std::string> &found) {
  std::vector<std::string> names;

  if (!util::listDirectory(dir, names))
    return;

  for (const std::string &name : names) {
    const std::string path = util::joinPath(dir, name);
    const std::string relative =
        below.empty() ? name : util::joinPath(below, name);

    if (util::isSymlink(path))
      continue;

    if (util::isDirectory(path))
      findEmbedded(path, relative, found);
    else if (name == "embedded.mobileprovision" ||
             name == "embedded.provisionprofile")
      found.push_back(relative);
  }
}

bool readEmbedded(const std::string &path,
                  const profile::TrustSettings &trust, int64_t now,
                  profile::Profile &read, std::string &error) {
  util::Bytes data;
  std::string problem;

  if (!util::readRegularFile(path, data, profile::MaxSize,
                             /*followLinks=*/false) ||
      !profile::read(data, trust, now, read, problem)) {
    error = path + ": " +
            (problem.empty() ? "unable to read the file" : problem);
    return false;
  }

  if (now >= read.expires) {
    error = path + ": the provisioning profile '" + read.name +
            "' has expired.";
    return false;
  }

  return true;
}

} // unnamed namespace

Provider::Provider(const std::vector<std::string> &namedPaths,
                   const profile::TrustSettings &profileTrust, int64_t time,
                   bool resolve)
    : named(namedPaths), trust(profileTrust), now(time),
      resolveIdentities(resolve), loaded(false) {}

std::vector<std::string>
Provider::getDestinationDevices(const std::string &sdkPlatform) const {
  std::vector<std::string> devices;

  for (const Destination &destination : destinations) {
    if (destination.sdkPlatform == sdkPlatform ||
        (destination.sdkPlatform.empty() && sdkPlatform != "watchos"))
      devices.push_back(destination.id);
  }

  return devices;
}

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
  result.team = wanted.team.empty() ? getSpecifierTeam(wanted.specifier)
                                    : wanted.team;
  const bool isNamed = !wanted.specifier.empty() || !wanted.uuid.empty();
  const bool required = table.isYes("PROVISIONING_PROFILE_REQUIRED");

  if (!isNamed && !required && !needsProfile(request))
    return result;

  if (request.bundleID.empty()) {
    if (isNamed || required)
      result.error = "\"" + request.target +
                     "\" has no bundle identifier, which a provisioning "
                     "profile needs.";

    return result;
  }

  std::vector<profile::Profile> candidates;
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

    selected = findProfiles(store, wanted, candidates, result.error);
  }

  if (selected == PROFILE_ERROR)
    return result;

  // The first candidate that the build can use.
  std::string problem;

  for (const profile::Profile &candidate : candidates) {
    std::string identity = request.identity;
    std::string fingerprint;
    std::string error;
    bool usable = true;

    if (resolveIdentities) {
      IdentityRequest wantedIdentity;
      wantedIdentity.selector = request.identity;
      wantedIdentity.keychains = request.keychains;
      wantedIdentity.profile = &candidate;
      wantedIdentity.team = result.team;
      wantedIdentity.macOS = request.macOS;
      usable = resolveIdentity(wantedIdentity, identity, fingerprint, error);
    }

    if (usable && request.authorize)
      usable = request.authorize(candidate, error);

    if (usable) {
      result.found = true;
      result.profile = candidate;
      result.identity = identity;
      result.fingerprint = fingerprint;

      if (result.team.empty() && !candidate.teams.empty())
        result.team = candidate.teams.front();

      return result;
    }

    if (problem.empty())
      problem = error;
  }

  if (isNamed) {
    result.error = problem;
    return result;
  }

  const std::string missing = "no provisioning profile for bundle "
                              "identifier '" +
                              request.bundleID + "'";

  if (required) {
    result.error = "\"" + request.target +
                   "\" requires a provisioning profile: " + missing +
                   " was found.";

    if (!problem.empty())
      result.error += "\n" + problem;

    for (const std::string &rejected : store.rejected)
      result.error += "\n" + rejected;
  } else {
    result.warning = "warning: " + missing +
                     " was found, the product is signed without one";

    if (!problem.empty())
      result.warning += " (" + problem + ")";
  }

  return result;
}

bool shareDevice(const std::vector<std::string> &a,
                 const std::vector<std::string> &b) {
  return std::any_of(a.begin(), a.end(), [&](const std::string &device) {
    return std::any_of(b.begin(), b.end(), [&](const std::string &other) {
      return util::asciiLower(device) == util::asciiLower(other);
    });
  });
}

bool checkEmbeddedProfile(const std::string &bundle, bool resigned,
                          const std::string &fingerprint,
                          const profile::TrustSettings &trust, int64_t now,
                          std::string &error) {
  const std::string contents = util::joinPath(bundle, "Contents");
  const std::string path =
      util::isDirectory(contents)
          ? util::joinPath(contents, "embedded.provisionprofile")
          : util::joinPath(bundle, "embedded.mobileprovision");

  if (!util::pathExists(path))
    return true;

  profile::Profile read;

  if (!readEmbedded(path, trust, now, read, error))
    return false;

  if (resigned) {
    const bool found = std::any_of(
        read.certificates.begin(), read.certificates.end(),
        [&](const util::Bytes &der) {
          x509::Certificate certificate;
          std::string ignored;
          return x509::parseCertificate(der, certificate, ignored) &&
                 x509::getFingerprint(certificate) == fingerprint;
        });

    if (!found) {
      error = bundle + " cannot be signed again: its provisioning profile '" +
              read.name +
              "' doesn't include the certificate of this signature.";
      return false;
    }
  }

  return true;
}

bool checkProductDevices(const std::string &product,
                         const std::vector<std::string> &main,
                         const std::vector<std::string> &watch,
                         const profile::TrustSettings &trust, int64_t now,
                         std::string &error) {
  std::vector<std::string> found;
  findEmbedded(product, std::string(), found);
  std::vector<std::string> common[2];
  bool limited[2] = {false, false};

  for (const std::string &relative : found) {
    profile::Profile read;

    if (!readEmbedded(util::joinPath(product, relative), trust, now, read,
                      error))
      return false;

    // Store and enterprise profiles name no devices.
    if (read.devices.empty())
      continue;

    const int group = util::startsWith(relative, "Watch/") ||
                              relative.find("/Watch/") != std::string::npos
                          ? 1
                          : 0;

    for (const std::string &device : group ? watch : main) {
      if (!shareDevice({device}, read.devices)) {
        error = relative + ": the provisioning profile '" + read.name +
                "' doesn't include the device " + device + ".";
        return false;
      }
    }

    if (!limited[group]) {
      limited[group] = true;
      common[group] = read.devices;
      continue;
    }

    std::vector<std::string> shared;

    for (const std::string &device : common[group]) {
      if (shareDevice({device}, read.devices))
        shared.push_back(device);
    }

    if (shared.empty()) {
      error = relative + ": the provisioning profile '" + read.name +
              "' has no device in common with the others of the product.";
      return false;
    }

    common[group] = shared;
  }

  return true;
}

bool hasNestedProfile(const std::string &product) {
  std::vector<std::string> found;
  findEmbedded(product, std::string(), found);
  return std::any_of(found.begin(), found.end(), [](const std::string &path) {
    return path != "embedded.mobileprovision" &&
           path != "Contents/embedded.provisionprofile";
  });
}

} // namespace signing
