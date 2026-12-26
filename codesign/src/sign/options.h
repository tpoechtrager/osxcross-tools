/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_SIGN_OPTIONS_H
#define OSXCROSS_CODESIGN_SIGN_OPTIONS_H

// What to put into a signature: the choices of the command line and, for
// the main executable of a bundle, what the bundle adds.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "common/base/macho/file.h"
#include "common/base/util/bytes.h"

namespace sign {

// Makes the CMS signature of signatures with a certificate. Without one,
// the signature is ad hoc and has an empty CMS blob.
class Signer {
public:
  virtual ~Signer() {}

  // The team ID for the CodeDirectory: the organizational unit of Apple's
  // developer certificates, empty for other certificates.
  virtual std::string getTeamID() const = 0;

  // The designated requirement of code with this identifier: a
  // requirements blob (MagicRequirements) with one entry.
  virtual bool getDesignatedRequirement(const std::string &identifier,
                                        util::Bytes &set,
                                        std::string &error) const = 0;

  // CMS SignedData (DER) over the first CodeDirectory blob, with the
  // CDHashes of all of them. hashTypes has the hash type of each one.
  virtual bool sign(const std::vector<util::Bytes> &codeDirectories,
                    const std::vector<uint8_t> &hashTypes, util::Bytes &cms,
                    std::string &error) const = 0;
};

// The parts of a signature that --preserve-metadata keeps from the old
// one.
constexpr unsigned PreserveIdentifier = 0x1;
constexpr unsigned PreserveRequirements = 0x2;
constexpr unsigned PreserveEntitlements = 0x4;
constexpr unsigned PreserveFlags = 0x8;
constexpr unsigned PreserveRuntime = 0x10;
constexpr unsigned PreserveLaunch = 0x20;
constexpr unsigned PreserveLibrary = 0x40;

struct Options {
  Options()
      : signer(nullptr), force(false), external(false), hasFlags(false),
        flags(0), hasEntitlements(false), forceLibraryEntitlements(false),
        hasRequirements(false), hasRuntimeVersion(false), runtimeVersion(0),
        hasPageSize(false), pageSize(0), preserve(0), hasInfoPlist(false),
        hasResources(false), universalLimit(macho::Fat32Limit) {}

  const Signer *signer;  // nullptr: ad hoc
  bool force;            // replace a signature that is not a linker's
  bool external;         // -D: return a signature instead of signed code
  std::string identifier; // -i; empty: derived
  std::string prefix;     // --prefix
  bool hasFlags;
  uint32_t flags;         // -o, without adhoc
  util::Bytes constraints[4]; // DER in slot order, starting at self
  bool hasEntitlements;
  std::string entitlements; // XML or binary property list, or a blob
  // Entitlements also for code that is not an executable (MH_EXECUTE).
  bool forceLibraryEntitlements;
  bool hasRequirements;
  // The requirements blob for code with this identifier, which the text of
  // -r may name as $self.identifier.
  std::function<bool(const std::string &identifier, util::Bytes &set,
                     std::string &error)>
      requirements;
  bool hasRuntimeVersion;
  uint32_t runtimeVersion;  // packed
  bool hasPageSize;
  uint32_t pageSize;        // a power of two, or 0 for one page
  // The hash types, the primary CodeDirectory first; empty: chosen by the
  // deployment target of each architecture.
  std::vector<uint8_t> hashTypes;
  unsigned preserve;        // Preserve*

  // For the main executable of a bundle: Info.plist (special slot 1) and
  // _CodeSignature/CodeResources (special slot 3).
  bool hasInfoPlist;
  util::Bytes infoPlist;
  // Set for the main code of a bundle. The identifier is then derived from
  // the bundle, not from the name of the file (deriveBundleIdentifier()).
  std::string bundleName;
  bool hasResources;
  util::Bytes resources;
  // The limit of macho::checkSliceSizes(), lower in tests only.
  uint64_t universalLimit;
};

} // namespace sign

#endif // OSXCROSS_CODESIGN_SIGN_OPTIONS_H
