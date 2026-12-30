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

#ifndef OSXCROSS_COMMON_CODESIGN_VERIFY_DISK_IMAGE_H
#define OSXCROSS_COMMON_CODESIGN_VERIFY_DISK_IMAGE_H

// Checking the signature of a disk image: the CodeDirectories against the
// data before the signature and the trailer in special slot 6, and the CMS
// signature. The data is read in pieces.

#include "common/codesign/dmg/image.h"
#include "common/codesign/verify/signature.h"

namespace verify {

// 'image' is what the parser of the image has found. Sets result.status and,
// for a valid signature, adds it to result.verified.
void verifyParsedDiskImage(const dmg::Source &source, const dmg::Image &image,
                           const Options &options, Result &result);

} // namespace verify

#endif // OSXCROSS_COMMON_CODESIGN_VERIFY_DISK_IMAGE_H
