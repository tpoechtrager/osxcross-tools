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


#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_APPLE_DOUBLE_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_APPLE_DOUBLE_H

// The AppleDouble file "._<name>" that carries the extended attributes of
// <name> in archives that cannot hold them, such as the cpio payload of a
// package.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"

namespace archive {

// The attributes as macOS restores them: those of the "ATTR" header that
// copyfile() appends to the Finder information, com.apple.FinderInfo if it is
// not all zero and com.apple.ResourceFork if it has data. False if the bytes
// are not an AppleDouble file of version 2, an offset or length of it is
// outside of them, or the attributes together are larger than the file (its
// values overlap then).
bool parseAppleDouble(const std::vector<uint8_t> &data,
                      std::vector<platform::Attribute> &attributes);

// The "._" file of 'attributes' as Apple's pkgbuild writes it: the Finder
// information, the other attributes in the order given, then the resource
// fork. Fails for Finder information that is not 32 bytes, a name of more
// than 127 bytes and attributes of 4 GiB or more.
bool writeAppleDouble(const std::vector<platform::Attribute> &attributes,
                      std::vector<uint8_t> &data, std::string &error);

// In an AppleDouble file, macOS stores com.apple.quarantine as "q/", the
// value and a NUL. These change the attribute between the two forms: encode
// before writeAppleDouble(), decode after parseAppleDouble().
void encodeQuarantine(std::vector<platform::Attribute> &attributes);
void decodeQuarantine(std::vector<platform::Attribute> &attributes);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_APPLE_DOUBLE_H
