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

#ifndef OSXCROSS_CODESIGN_VERIFY_SIGNATURE_H
#define OSXCROSS_CODESIGN_VERIFY_SIGNATURE_H

// What the checks of every kind of code share: the options, the result,
// and checking the CodeDirectories and the CMS signature of an embedded
// signature against the code it signs.

#include <cstdint>
#include <functional>
#include <string>

#include "common/base/util/bytes.h"
#include "common/codesign/signature/detached.h"

namespace verify {

struct Options {
  Options()
      : external(nullptr), hasInfoPlist(false), hasResources(false),
        quick(false), ignoreResources(false), strictSymlinks(false),
        strictSideband(false), strict(true) {}

  const signature::DetachedSignature *external; // -D, main code only

  // The Info.plist and CodeResources of a bundle, for special slots 1
  // and 3.
  bool hasInfoPlist;
  util::Bytes infoPlist;
  bool hasResources;
  util::Bytes resources;

  // Only this architecture; empty: all of them.
  std::string architecture;

  // Checks the signature without the code pages and without CodeResources
  // (special slot 3), as Apple's codesign checks nested code without
  // --deep (kSecCSBasicValidateOnly | kSecCSQuickCheck).
  bool quick;

  // Unlike a quick check, --ignore-resources still checks all code pages.
  bool ignoreResources;
  bool strictSymlinks;
  bool strictSideband;
  // Unless --no-strict: Apple's codesign refuses resource rules that omit
  // more than it allows (kSecCSStrictValidate).
  bool strict;

  // Checks the CMS signature of a signature that is not ad hoc; sets the
  // message and returns false if it is not valid. Without it, such
  // signatures are invalid.
  std::function<bool(const signature::EmbeddedSignature &, std::string &)>
      verifyCMS;
};

enum Status {
  VALID,
  NOT_SIGNED,  // "code object is not signed at all"
  INVALID,     // the code or the signature were modified
  INVALID_INFO_PLIST, // Info.plist does not match special slot 1
  // CodeResources is missing or does not match special slot 3.
  INVALID_RESOURCE_DIRECTORY,
  // A bundle whose signature does not seal its resources.
  NO_RESOURCES,
  // Resource rules that omit files that Apple's codesign does not allow
  // to omit, or only version 1 rules.
  WEAK_RESOURCE_RULES,
  WEAK_RESOURCE_ENVELOPE,
  UNSUITABLE,  // not a Mach-O file, or a damaged one
  NO_ARCHITECTURE, // the file does not have Options::architecture
};

struct Result {
  Result() : status(VALID) {}

  Status status;
  std::string detail;       // what is wrong, for -vvv
  std::string architecture; // of the problem, for universal files
};

// The files whose hashes special slots 1, 3 and 6 hold. They are not
// blobs of the signature.
struct Components {
  Components() : hasInfoPlist(false), hasResources(false),
                 hasRepSpecific(false) {}

  bool hasInfoPlist;
  util::Bytes infoPlist;
  bool hasResources;
  util::Bytes resources;
  bool hasRepSpecific;
  util::Bytes repSpecific;
};

// Checks every CodeDirectory of 'embedded': that it covers 'code' up to
// 'codeLimit', the hash of every page, the hashes of the blobs and of
// 'components' in the special slots, and that all of them name the same
// code. Then the CMS signature with options.verifyCMS. Sets
// result.status to INVALID and returns false otherwise.
bool checkSignature(const uint8_t *code, uint64_t codeLimit,
                    const signature::EmbeddedSignature &embedded,
                    const Components &components, const Options &options,
                    Result &result);

} // namespace verify

#endif // OSXCROSS_CODESIGN_VERIFY_SIGNATURE_H
