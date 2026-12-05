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

#ifndef OSXCROSS_CODESIGN_VERIFY_MACHO_H
#define OSXCROSS_CODESIGN_VERIFY_MACHO_H

// Checking the signatures of a Mach-O file: every hash of every
// CodeDirectory, the special slots and the layout. The CMS signature of a
// signature with a certificate is checked by the function that
// Options::verifyCMS names.

#include <functional>
#include <string>

#include "signature/embedded.h"
#include "util/bytes.h"

namespace verify {

struct Options {
  Options() : hasInfoPlist(false), hasResources(false) {}

  // The Info.plist and CodeResources of a bundle, for special slots 1
  // and 3.
  bool hasInfoPlist;
  util::Bytes infoPlist;
  bool hasResources;
  util::Bytes resources;

  // Only this architecture; empty: all of them.
  std::string architecture;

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
  UNSUITABLE,  // not a Mach-O file, or a damaged one
  NO_ARCHITECTURE, // the file does not have Options::architecture
};

struct Result {
  Result() : status(VALID) {}

  Status status;
  std::string detail;       // what is wrong, for -vvv
  std::string architecture; // of the problem, for universal files
};

Result verifyMachO(const util::Bytes &data, const Options &options);

} // namespace verify

#endif // OSXCROSS_CODESIGN_VERIFY_MACHO_H
