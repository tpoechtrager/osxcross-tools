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

#ifndef OSXCROSS_COMMON_CODESIGN_VERIFY_DIRECTORY_H
#define OSXCROSS_COMMON_CODESIGN_VERIFY_DIRECTORY_H

// Which of the CodeDirectories of a signature codesign shows and in which
// order. A signature can have one for each hash type; the format only says
// that the first one is the primary directory. The choice is what Apple's
// codesign does (measured on macOS 26), not a property of the format:
// verification checks every directory.

#include <cstddef>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/embedded.h"

namespace verify {

// The CodeDirectory that Apple's codesign shows and whose CDHash it uses:
// the first of SHA-384, SHA-256, truncated SHA-256 and SHA-1; if the
// signature has none of them, the primary one. 'blob' receives its bytes.
const signature::CodeDirectory &getBestDirectory(
    const signature::EmbeddedSignature &embedded, util::Bytes *blob = nullptr);

// The indexes of the CodeDirectories in the order of their hash types, in
// which Apple's codesign lists them. Directories with the same hash type
// stay in the order of the signature.
std::vector<size_t> getDirectoriesByHashType(
    const signature::EmbeddedSignature &embedded);

} // namespace verify

#endif // OSXCROSS_COMMON_CODESIGN_VERIFY_DIRECTORY_H
