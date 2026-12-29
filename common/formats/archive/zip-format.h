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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_ZIP_FORMAT_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_ZIP_FORMAT_H

// The constants of the ZIP format (PKWARE's APPNOTE.TXT) that zip-reader.cpp
// and zip-writer.cpp share.

#include <cstddef>
#include <cstdint>

namespace archive {
namespace zip {

const uint32_t LocalSignature = 0x04034b50;
const uint32_t CentralSignature = 0x02014b50;
const uint32_t EndSignature = 0x06054b50;
const uint32_t Zip64EndSignature = 0x06064b50;
const uint32_t Zip64LocatorSignature = 0x07064b50;
const uint32_t DescriptorSignature = 0x08074b50;

const size_t LocalSize = 30;   // of a local header without name and extra
const size_t CentralSize = 46; // of a central header without its texts
const size_t EndSize = 22;     // of the end record without the comment
const size_t Zip64EndSize = 56;
const size_t Zip64LocatorSize = 20;

// Bits of the general purpose flags.
const uint16_t FlagEncrypted = 0x0001;
const uint16_t FlagDescriptor = 0x0008;
const uint16_t FlagStrongEncryption = 0x0040;
const uint16_t FlagUTF8 = 0x0800;

const uint16_t MethodStored = 0;
const uint16_t MethodDeflated = 8;
const uint16_t MethodAes = 99;

// A field with this value is in the Zip64 extra field.
const uint32_t Max32 = 0xffffffff;
const uint16_t Max16 = 0xffff;

// Extra fields.
const uint16_t ExtraZip64 = 0x0001;
const uint16_t ExtraTimestamp = 0x5455; // Info-ZIP extended timestamp
const uint16_t ExtraUnixOld = 0x5855;   // Info-ZIP, atime, mtime, uid, gid

// The file types of UNIX modes.
const uint32_t TypeMask = 0170000;
const uint32_t TypeDirectory = 0040000;
const uint32_t TypeRegular = 0100000;
const uint32_t TypeSymlink = 0120000;

// The host systems of "version made by" whose external attributes hold a
// UNIX mode.
const unsigned HostUnix = 3;
const unsigned HostDarwin = 19;

} // namespace zip
} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_ZIP_FORMAT_H
