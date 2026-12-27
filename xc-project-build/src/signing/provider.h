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

#ifndef OSXCROSS_XC_PROJECT_BUILD_SIGNING_PROVIDER_H
#define OSXCROSS_XC_PROJECT_BUILD_SIGNING_PROVIDER_H

// The provisioning profile and identity of the targets of a build.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "settings/table.h"
#include "signing/profile-store.h"

namespace signing {

struct TargetRequest {
  TargetRequest() : table(nullptr), macOS(false) {}

  const settings::Table *table;
  std::string target;   // its name, for messages
  std::string bundleID; // without variables
  std::string identity; // CODE_SIGN_IDENTITY, not empty and not "-"
  std::vector<std::string> keychains; // of --keychain
  bool macOS;
  // The entitlements without a profile; on macOS they decide whether the
  // product needs one.
  plist::Value entitlements;
  // Whether the profile allows the entitlements of the product; an empty
  // function allows every profile.
  std::function<bool(const profile::Profile &, std::string &)> authorize;
};

struct TargetProfile {
  TargetProfile() : found(false) {}

  bool found;
  profile::Profile profile;
  std::string identity; // what codesign gets for --sign
  std::string fingerprint; // of its certificate, if it was looked up
  std::string team;        // of the target, may be empty
  std::string warning;  // "warning: ..." for the log, or empty
  std::string error;    // the build cannot sign the target
};

class Provider {
public:
  // `named` are profile files and directories; the default directories are
  // searched too. Without resolveIdentities, no identity is looked up (no key
  // is read), and the identity stays as configured.
  Provider(const std::vector<std::string> &named,
           const profile::TrustSettings &trust, int64_t now,
           bool resolveIdentities);

  // The profile of an app, app extension or XPC service that is signed: the
  // newest one that fits, has an identity and allows the entitlements. A
  // profile that the settings name must be there and suitable. Without one, a
  // suitable installed one is used if CODE_SIGN_STYLE is not Manual and the
  // product needs one: always on the platforms other than macOS, on macOS only
  // with entitlements that need it. A product that needs one and has none is
  // signed without it, with a warning, or with
  // PROVISIONING_PROFILE_REQUIRED=YES is an error.
  TargetProfile resolve(const TargetRequest &request);

  // A device of "-destination id=", which the profiles of its platform must
  // have.
  struct Destination {
    std::string sdkPlatform; // empty: any but that of the watch
    std::string id;
  };
  std::vector<Destination> destinations;

  std::vector<std::string>
  getDestinationDevices(const std::string &sdkPlatform) const;

  bool resolvesIdentities() const { return resolveIdentities; }

private:
  std::vector<std::string> named;
  profile::TrustSettings trust;
  int64_t now;
  bool resolveIdentities;
  bool loaded;
  std::string loadError;
  ProfileStore store;
};

// The profile that a bundle which was copied into a product has embedded, if
// it has one: it must not have expired. With resigned, the copy is signed
// again, so that its profile must have the certificate of 'fingerprint'
// (empty: an ad hoc signature, or one that was not looked up).
bool checkEmbeddedProfile(const std::string &bundle, bool resigned,
                          const std::string &fingerprint,
                          const profile::TrustSettings &trust, int64_t now,
                          std::string &error);

// The profiles of a whole product must have a device in common, those below
// Watch/ among themselves; 'main' and 'watch' are devices that each of the two
// groups must have.
bool checkProductDevices(const std::string &product,
                         const std::vector<std::string> &main,
                         const std::vector<std::string> &watch,
                         const profile::TrustSettings &trust, int64_t now,
                         std::string &error);

// Whether code inside the product has a profile of its own.
bool hasNestedProfile(const std::string &product);

// Whether two profiles with these devices have one in common.
bool shareDevice(const std::vector<std::string> &a,
                 const std::vector<std::string> &b);

// The trust of the profiles: Apple's roots. Tests build a program with theirs.
profile::TrustSettings getProfileTrust();

} // namespace signing

#endif // OSXCROSS_XC_PROJECT_BUILD_SIGNING_PROVIDER_H
