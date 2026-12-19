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

#ifndef OSXCROSS_CODESIGN_SIGN_DETACHED_H
#define OSXCROSS_CODESIGN_SIGN_DETACHED_H

// Generic code includes ordinary files signed with -D and the Info.plist
// of a bundle without a main executable. Apple's codesign on macOS 26
// uses CodeDirectories of version 0x20100 with one hash over the whole
// file (or one per page with --pagesize), SHA-1 and SHA-256 by default,
// no runtime version, and entitlements only with
// --force-library-entitlements.

#include <string>

#include "common/base/util/bytes.h"
#include "sign/options.h"
#include "common/codesign/signature/embedded.h"

namespace sign {

// The SuperBlob of the signature of 'code'. options.infoPlist and
// options.resources go into special slots 1 and 3. 'old' is the old
// signature that --preserve-metadata keeps parts of, or nullptr.
// 'derivedIdentifier' applies without -i and a kept identifier.
bool signDetached(const util::Bytes &code,
                  const std::string &derivedIdentifier,
                  const Options &options,
                  const signature::EmbeddedSignature *old,
                  util::Bytes &superBlob, std::string &error);

} // namespace sign

#endif // OSXCROSS_CODESIGN_SIGN_DETACHED_H
