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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_HFS_NAMES_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_HFS_NAMES_H

// The names of HFS+: how macOS stores a POSIX name in the catalog and how it
// orders the names (TN1150, and measured on macOS 27). The reader of the
// volumes is hfsplus.h.

#include <cstddef>
#include <string>

namespace image {

// The longest name of a file, folder or volume, in UTF-16 units.
const size_t MaxHfsNameLength = 255;
// The longest name of an extended attribute: the keys of the attributes tree
// have at most 266 bytes.
const size_t MaxHfsAttributeNameLength = 127;

// The UTF-16 units that HFS+ stores for the UTF-8 'name' of a file, folder or
// volume: ':' as '/', U+2400 as NUL, decomposed as in Unicode 3.2 except for
// U+2000 to U+2FFF, U+F900 to U+FAFF and supplementary characters, and the
// combining marks in canonical order. Fails for bytes that are not UTF-8, for
// U+FFFE and U+FFFF, for more than 255 units and for a name that is empty or
// has only characters that the comparison ignores.
bool encodeHfsName(const std::string &name, std::u16string &units,
                   std::string &error);

// The UTF-16 units of the name of an extended attribute, which HFS+ stores as
// it is. Fails for bytes that are not UTF-8 and for more than 127 units.
bool encodeHfsAttributeName(const std::string &name, std::u16string &units,
                            std::string &error);

// The key of a name in the catalog: case folded, without the ignored
// characters. Names are equal if their keys are, and the catalog is in the
// order of the keys (compared unit by unit).
std::u16string foldHfsName(const std::u16string &units);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_HFS_NAMES_H
