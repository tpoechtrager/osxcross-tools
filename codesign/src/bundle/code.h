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

#ifndef OSXCROSS_CODESIGN_BUNDLE_CODE_H
#define OSXCROSS_CODESIGN_BUNDLE_CODE_H

// Signing bundles and the code nested in them.

#include <string>

#include "bundle/resources.h"
#include "common/base/util/bytes.h"
#include "sign/options.h"

namespace bundle {

// The CDHash (20 bytes) and the designated requirement (text) of signed
// code: a Mach-O file, the main executable of a bundle or a bundle without
// one. Code without a designated requirement is designated by its CDHash.
bool getCodeIdentity(const std::string &path, util::Bytes &cdHash,
                     std::string &requirement, std::string &error);

struct SignOptions {
  SignOptions()
      : deep(false), dryRun(false), strict(true), sideband(CHECK_XATTRS),
        output(nullptr), sealUnsigned(false) {}

  sign::Options sign;
  bool deep;                 // sign nested code first
  bool dryRun;               // compute signatures without writing them
  bool strict;               // refuse what checkStructure() finds
  Sideband sideband;
  util::Bytes *output;       // -D: the signature instead of file edits
  std::string bundleVersion; // of a versioned framework
  // Seals a file in a place for nested code that is not Mach-O by its hash,
  // also without a signature. Set for nested code of 'deep'.
  bool sealUnsigned;
};

// Signs a bundle: the nested code if 'deep' is set (otherwise it must be
// signed already, scripts and other files included), then
// _CodeSignature/CodeResources and the main executable, or the files of
// detached.h for a bundle without one. Other files in _CodeSignature are
// removed.
// No changes are installed until all signatures are ready. If installing
// a file fails, restore earlier files in reverse order.
bool signBundle(const std::string &path, const SignOptions &options,
                std::string &error);

// The identifier in the signature of the first architecture of a Mach-O
// file, or an empty string.
std::string readSignedIdentifier(const std::string &path);

} // namespace bundle

#endif // OSXCROSS_CODESIGN_BUNDLE_CODE_H
