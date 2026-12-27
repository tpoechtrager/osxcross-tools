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

#ifndef OSXCROSS_XC_PROJECT_BUILD_SIGNING_IDENTITY_H
#define OSXCROSS_XC_PROJECT_BUILD_SIGNING_IDENTITY_H

// The identity that signs a product with a provisioning profile: one of those
// whose certificate the profile has.

#include <string>
#include <vector>

#include "common/codesign/profile/profile.h"

namespace signing {

struct IdentityRequest {
  IdentityRequest() : profile(nullptr), macOS(false) {}

  std::string selector; // CODE_SIGN_IDENTITY, not empty and not "-"
  std::vector<std::string> keychains; // of --keychain
  // The identity must be one of the profile's; without a profile, any one
  // that the selector names.
  const profile::Profile *profile;
  // If not empty, the team that a certificate with an organizational unit
  // must be of.
  std::string team;
  // If not empty, the OID of an extension that the certificate should have;
  // such certificates are taken first.
  std::string marker;
  bool macOS;
};

// The --keychain options of OTHER_CODE_SIGN_FLAGS.
std::vector<std::string>
getKeychains(const std::vector<std::string> &codeSignFlags);

// Whether OTHER_CODE_SIGN_FLAGS has --deep, which signs nested code again.
bool hasDeepFlag(const std::vector<std::string> &flags);

// The first flag of OTHER_CODE_SIGN_FLAGS that would change the identity,
// identifier or entitlements that were chosen for a provisioning profile, or
// what codesign does; empty if there is none.
std::string findOverridingFlag(const std::vector<std::string> &flags);

// Finds the identity and checks that the profile has its certificate.
// 'argument' is what codesign gets for --sign: the SHA-1 of the certificate,
// or the selector if that names a file. The selector is
// - a file with one identity,
// - "Apple Development", "Apple Distribution", "Developer ID Application" or
//   one of Xcode's older names for these (any certificate of that purpose),
// - else a SHA-1 or a part of a certificate's name, as for codesign.
// Of several certificates with a private key, the one issued last is taken.
// A file with a password is opened as by codesign, with its variables.
// 'fingerprint' is the SHA-1 of the certificate that was found.
bool resolveIdentity(const IdentityRequest &request, std::string &argument,
                     std::string &fingerprint, std::string &error);

} // namespace signing

#endif // OSXCROSS_XC_PROJECT_BUILD_SIGNING_IDENTITY_H
