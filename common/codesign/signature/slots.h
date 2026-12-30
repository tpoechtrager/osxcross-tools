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

#ifndef OSXCROSS_COMMON_CODESIGN_SIGNATURE_SLOTS_H
#define OSXCROSS_COMMON_CODESIGN_SIGNATURE_SLOTS_H

// The slots of the embedded signature, the types of the entries of its
// SuperBlob (blob/blob.h has the container).

#include <cstdint>

namespace signature {

// 1 to 11 are also the special slots of the CodeDirectory, which hold the
// hashes of these blobs or files.
constexpr uint32_t SlotCodeDirectory = 0;
constexpr uint32_t SlotInfo = 1;
constexpr uint32_t SlotRequirements = 2;
constexpr uint32_t SlotResources = 3;
constexpr uint32_t SlotApplication = 4;
constexpr uint32_t SlotEntitlements = 5;
constexpr uint32_t SlotRepSpecific = 6;
constexpr uint32_t SlotDEREntitlements = 7;
constexpr uint32_t SlotLaunchConstraintSelf = 8;
constexpr uint32_t SlotLaunchConstraintParent = 9;
constexpr uint32_t SlotLaunchConstraintResponsible = 10;
constexpr uint32_t SlotLibraryConstraint = 11;
constexpr uint32_t SlotAlternateCodeDirectories = 0x1000;
constexpr uint32_t AlternateCodeDirectoryLimit = 5;
constexpr uint32_t SlotSignature = 0x10000;
constexpr uint32_t SlotIdentification = 0x10001;
// The ticket of the notary service in the signature of a disk image.
constexpr uint32_t SlotTicket = 0x10002;

} // namespace signature

#endif // OSXCROSS_COMMON_CODESIGN_SIGNATURE_SLOTS_H
