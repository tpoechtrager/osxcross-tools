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

#ifndef OSXCROSS_COMMON_CODESIGN_VERIFY_SIGNATURE_H
#define OSXCROSS_COMMON_CODESIGN_VERIFY_SIGNATURE_H

// What the checks of every kind of code share: the options, the result,
// and checking the CodeDirectories and the CMS signature of an embedded
// signature against the code it signs.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/codesign/requirements/requirements.h"
#include "common/codesign/signature/detached.h"

namespace verify {

enum Status {
  VALID,
  NOT_SIGNED,  // "code object is not signed at all"
  INVALID,     // the code or the signature were modified
  // The parts of the signature, or the signatures of the architectures, do
  // not fit together.
  UNSUPPORTED_SIGNATURE,
  UNTRUSTED,   // the certificate chain is not valid for code signing
  // A certificate was not valid at the time of the time-stamp, or now if
  // the signature asks for that (kSecCodeSignatureForceExpiration).
  EXPIRED,
  INVALID_INFO_PLIST, // Info.plist does not match special slot 1
  // CodeResources is missing or does not match special slot 3.
  INVALID_RESOURCE_DIRECTORY,
  // A bundle whose signature does not seal its resources.
  NO_RESOURCES,
  // Resource rules that omit files that Apple's codesign does not allow
  // to omit, or only version 1 rules.
  WEAK_RESOURCE_RULES,
  WEAK_RESOURCE_ENVELOPE,
  INVALID_RESOURCE_RULES,
  // CodeResources has entries that cannot be understood.
  INVALID_SEALED_RESOURCES,
  // Contents that nothing seals, next to Contents/ or in _CodeSignature/.
  UNSEALED_ROOT,
  UNSEALED_FRAMEWORK_ROOT,
  // A version of a nested framework that is not the current one.
  BAD_FRAMEWORK_VERSION,
  // The root directory of a framework shows another executable or
  // Info.plist than its current version.
  AMBIGUOUS_BUNDLE,
  NOT_REGULAR_FILE, // the main executable or Info.plist is a symbolic link
  // A universal file with data that belongs to no architecture.
  BAD_MAIN_EXECUTABLE,
  UNSUITABLE,  // not a Mach-O file, or a damaged one
  NO_ARCHITECTURE, // the file does not have Options::architecture
};

// The message of Apple's codesign; nullptr for VALID and NO_ARCHITECTURE.
const char *getMessage(Status status);

struct Options {
  Options()
      : external(nullptr), hasInfoPlist(false), hasResources(false),
        quick(false), ignoreResources(false), strictSymlinks(false),
        assumeSystemFiles(false), strictSideband(false), strict(true) {}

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
  // With 'strictSymlinks': see bundle::ResourceOptions.
  bool assumeSystemFiles;
  bool strictSideband;
  // Unless --no-strict or --strict=none: Apple's codesign refuses resource
  // rules that omit more than it allows (kSecCSStrictValidate).
  bool strict;

  // Checks the CMS signature of a signature that is not ad hoc and returns
  // the certificates that it has accepted, the signer first; sets the
  // message and returns another status than VALID if the signature is not
  // valid. Without it, such signatures are invalid.
  std::function<Status(const signature::EmbeddedSignature &,
                       std::vector<requirements::Certificate> &,
                       std::string &)>
      verifyCMS;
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

struct Result;

// The hashes of the pages of the code as 'directory' counts them (up to its
// code limit). False if the code cannot be read.
typedef std::function<bool(const signature::CodeDirectory &directory,
                           std::vector<util::Bytes> &hashes)>
    PageHashes;

// A signature that checkSignature() has accepted. Only checkSignature()
// makes these objects, and makeContext() takes nothing else, so that a
// requirement never sees a certificate or an Info.plist that was not
// checked.
class VerifiedCode {
public:
  const signature::EmbeddedSignature &getSignature() const {
    return embedded;
  }

  // The accepted certificates of the CMS signature, the signer first; none
  // for an ad hoc signature, whatever its CMS blob contains.
  const std::vector<requirements::Certificate> &getCertificates() const {
    return certificates;
  }

  // Empty if the signature does not seal an Info.plist.
  const util::Bytes &getInfoPlist() const { return infoPlist; }

private:
  friend bool checkSignature(const PageHashes &pages, uint64_t codeLimit,
                             const signature::EmbeddedSignature &embedded,
                             const Components &components,
                             const Options &options, Result &result);

  VerifiedCode() {}

  signature::EmbeddedSignature embedded;
  std::vector<requirements::Certificate> certificates;
  util::Bytes infoPlist;
};

struct Result {
  Result() : status(VALID) {}

  Status status;
  std::string detail;       // what is wrong, for -vvv
  std::string architecture; // of the problem, for universal files
  // Each signature that was accepted, one for each checked architecture.
  // Complete only if 'status' is VALID.
  std::vector<VerifiedCode> verified;
};

// Checks every CodeDirectory of 'embedded': that it covers 'code' up to
// 'codeLimit', the hash of every page, the hashes of the blobs and of
// 'components' in the special slots, and that all of them name the same
// code. Then the CMS signature with options.verifyCMS, unless the
// CodeDirectory that identifies the code (verify::getBestDirectory()) is
// ad hoc. Adds the signature to result.verified, or sets result.status and
// returns false.
bool checkSignature(const uint8_t *code, uint64_t codeLimit,
                    const signature::EmbeddedSignature &embedded,
                    const Components &components, const Options &options,
                    Result &result);

// The same for code that is not in memory.
bool checkSignature(const PageHashes &pages, uint64_t codeLimit,
                    const signature::EmbeddedSignature &embedded,
                    const Components &components, const Options &options,
                    Result &result);

} // namespace verify

#endif // OSXCROSS_COMMON_CODESIGN_VERIFY_SIGNATURE_H
