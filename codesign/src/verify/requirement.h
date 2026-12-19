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

#ifndef OSXCROSS_CODESIGN_VERIFY_REQUIREMENT_H
#define OSXCROSS_CODESIGN_VERIFY_REQUIREMENT_H

// The designated requirement of signed code, and what a requirement is
// evaluated against.

#include <string>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/base/macho/image.h"
#include "common/codesign/requirements/requirements.h"
#include "common/codesign/signature/embedded.h"

namespace verify {

// The designated requirement in the requirement set of the signature, or
// the implicit one of code without it (getImplicitRequirement()).
// 'isExplicit' tells which it is.
bool getDesignatedRequirement(const signature::EmbeddedSignature &embedded,
                              util::Bytes &requirement, bool &isExplicit,
                              std::string &error);

// The implicit designated requirement of one architecture as Apple's
// codesign writes it: "cdhash H"..." or cdhash H"..."" with the CDHashes of
// all CodeDirectories, truncated to 20 bytes, in the order of their hash
// types.
std::string getImplicitRequirement(
    const signature::EmbeddedSignature &embedded);

// The identifier, CDHash, platform and entitlements of the signature, and
// the Info.plist ('infoPlist' may be null). The certificates are filled in
// by the caller.
requirements::Context makeContext(
    const signature::EmbeddedSignature &embedded, const macho::Image &image,
    const plist::Value *infoPlist, plist::Value &entitlementsStorage);

} // namespace verify

#endif // OSXCROSS_CODESIGN_VERIFY_REQUIREMENT_H
