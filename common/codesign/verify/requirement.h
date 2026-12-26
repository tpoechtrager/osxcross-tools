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

#ifndef OSXCROSS_COMMON_CODESIGN_VERIFY_REQUIREMENT_H
#define OSXCROSS_COMMON_CODESIGN_VERIFY_REQUIREMENT_H

// The designated requirement of signed code, and what a requirement is
// evaluated against.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/codesign/requirements/requirements.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/verify/signature.h"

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

// What a requirement can ask about code: the identifier, CDHash, platform,
// certificates, entitlements and Info.plist. The context points into 'code'
// and into the two plists, which only store values. False if the entitlements
// cannot be read; the context is then without them.
bool makeContext(const VerifiedCode &code, plist::Value &infoPlistStorage,
                 plist::Value &entitlementsStorage,
                 requirements::Context &context);

// Whether one architecture satisfies the requirement. As for Apple's codesign
// on macOS 26, code with entitlements that cannot be read satisfies none. Fails
// if the requirement is not valid.
bool evaluateRequirement(const VerifiedCode &code,
                         const util::Bytes &requirement, bool &satisfied,
                         std::string &error);

// Whether all of 'verified', the signatures of the architectures of a file,
// satisfy the requirement. Fails if there are none.
bool checkRequirement(const std::vector<VerifiedCode> &verified,
                      const util::Bytes &requirement, bool &satisfied,
                      std::string &error);

} // namespace verify

#endif // OSXCROSS_COMMON_CODESIGN_VERIFY_REQUIREMENT_H
