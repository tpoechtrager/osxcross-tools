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

#ifndef OSXCROSS_COMMON_CODESIGN_PROFILE_PROFILE_H
#define OSXCROSS_COMMON_CODESIGN_PROFILE_PROFILE_H

// Provisioning profiles (.mobileprovision and .provisionprofile): a CMS
// SignedData whose content is a property list, signed by Apple.
//
// Only the property list is read. Apple's newer profiles carry a second,
// authoritative form in "DER-Encoded-Profile" (TN3125), which is not
// compared with it; a device may therefore reject a profile that this reader
// accepts. Revocation is not checked, as that needs the network.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"

namespace profile {

// A larger file is not read.
constexpr size_t MaxSize = 4 * 1024 * 1024;

// The roots that a profile's chain must end at. The rules for the signer
// below them are fixed (see read()).
struct TrustSettings {
  std::vector<util::Bytes> roots; // DER
};

// Apple's root certificates.
TrustSettings getAppleTrust();

// The distribution purpose of a profile, by its devices and its platform.
enum Type {
  DEVELOPMENT,  // named devices, and on iOS get-task-allow
  ADHOC,        // named devices without get-task-allow; not on macOS
  APPSTORE,     // no devices
  ENTERPRISE,   // all devices; not on macOS
  DEVELOPER_ID  // all devices; macOS only
};

struct Profile {
  Profile()
      : provisionsAllDevices(false), xcodeManaged(false), created(0),
        expires(0) {}

  std::string uuid;
  std::string name;
  std::vector<std::string> teams;    // TeamIdentifier
  std::vector<std::string> prefixes; // ApplicationIdentifierPrefix
  std::vector<std::string> platforms; // "iOS", "tvOS", "OSX", ...
  std::vector<std::string> devices;   // ProvisionedDevices
  bool provisionsAllDevices;
  bool xcodeManaged;
  int64_t created; // seconds since 1970
  int64_t expires;
  std::vector<util::Bytes> certificates; // DeveloperCertificates
  plist::Value entitlements;
  util::Bytes data; // the whole file, to embed exactly what was checked
};

// Whether the profile is for the platform: one of Profile::platforms.
bool hasPlatform(const Profile &profile, const std::string &platform);

Type getType(const Profile &profile);

// The name of a type as in Xcode's messages, such as "iOS App Development".
std::string getTypeName(Type type, bool macOS);

// Verifies and reads a profile. No field is returned unless all of this
// holds:
// - the file is one SignedData with its content and one signer, whose
//   signature matches the content;
// - the signer is one that Apple's trust policies accept for profiles
//   (Security, trust/headers/SecPolicyPriv.h), below one of 'trust.roots',
//   with three certificates:
//   * SecPolicyCreateiPhoneProvisioningProfileSigning: the signer "Apple
//     iPhone OS Provisioning Profile Signing", issued by "Apple iPhone
//     Certification Authority"; no check of validity periods;
//   * SecPolicyCreateOSXProvisioningProfileSigning: an issuer with the marker
//     1.2.840.113635.100.6.2.1 (Apple's WWDR CA) and a signer with the key
//     usage digitalSignature and the marker 1.2.840.113635.100.4.11. The
//     Apple WWDR CPS 3.0, 4.11.10, prints that marker as
//     1.2.840.113635.4.11, which is accepted too. The certificates must be
//     valid at the creation date of the profile.
//   Either policy is accepted for every platform.
// - the property list has the fields of Profile, is not made more than a day
//   after 'now', and does not expire before it is made.
// An expired profile is read; see Profile::expires. On failure, 'error'
// names the signer and its issuer if they are what was rejected.
bool read(const util::Bytes &file, const TrustSettings &trust, int64_t now,
          Profile &profile, std::string &error);

} // namespace profile

#endif // OSXCROSS_COMMON_CODESIGN_PROFILE_PROFILE_H
