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

#ifndef OSXCROSS_CODESIGN_VERIFY_DMG_H
#define OSXCROSS_CODESIGN_VERIFY_DMG_H

// Checking the signature of a disk image: the CodeDirectories against the
// data before the signature and the trailer in special slot 6, and the CMS
// signature.

#include "common/base/util/bytes.h"
#include "dmg/dmg.h"
#include "common/codesign/verify/signature.h"

namespace verify {

Result verifyDiskImage(const util::Bytes &data, const Options &options);
Result verifyDiskImage(const dmg::Source &source, const Options &options);

} // namespace verify

#endif // OSXCROSS_CODESIGN_VERIFY_DMG_H
