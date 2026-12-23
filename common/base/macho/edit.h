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

#ifndef OSXCROSS_COMMON_BASE_MACHO_EDIT_H
#define OSXCROSS_COMMON_BASE_MACHO_EDIT_H

// Changes to a thin Mach-O file for its code signature. The signature is
// the last thing in the file, at the end of __LINKEDIT, which must be the
// last segment. This is how ld64, ld64.lld and Apple's codesign lay it out.

#include <cstdint>
#include <string>

#include "common/base/util/bytes.h"
#include "common/base/macho/image.h"

namespace macho {

// Removes LC_CODE_SIGNATURE and the signature, and shrinks __LINKEDIT.
// The load commands after LC_CODE_SIGNATURE move up. Fails if the file has
// no signature or it is not at the end of the file.
bool removeSignature(util::Bytes &slice, std::string &error);

// The offset of a signature that is appended to a slice of 'size' bytes:
// aligned to 16 bytes. Fails if it does not fit into the 32-bit field of
// LC_CODE_SIGNATURE.
bool getAppendedOffset(uint64_t size, uint32_t &offset, std::string &error);

// Returns the offset that reserveSignature() would return for the parsed
// 'image' of 'slice', with the same failures, without changing the slice.
bool getSignatureOffset(const util::Bytes &slice, const Image &image,
                        uint32_t &offset, std::string &error);

// Makes room for a signature of 'size' bytes and returns its offset. A file
// with a signature keeps its LC_CODE_SIGNATURE, the offset and, as far as
// they fit, the bytes of the old signature, as with Apple's codesign;
// otherwise the load command is added after the others and the signature
// starts at the end of the file, aligned to 16 bytes, after zeros.
// __LINKEDIT grows to cover it. Fails if there is no room for another load
// command (the file was linked with too little -headerpad), or if
// __LINKEDIT is not at the end of the file.
bool reserveSignature(util::Bytes &slice, uint32_t size, uint32_t &offset,
                      std::string &error);

} // namespace macho

#endif // OSXCROSS_COMMON_BASE_MACHO_EDIT_H
