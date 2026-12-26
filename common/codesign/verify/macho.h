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

#ifndef OSXCROSS_COMMON_CODESIGN_VERIFY_MACHO_H
#define OSXCROSS_COMMON_CODESIGN_VERIFY_MACHO_H

// Checking the signatures of a Mach-O file: every hash of every
// CodeDirectory, the special slots and the layout. The CMS signature of a
// signature with a certificate is checked by the function that
// Options::verifyCMS names.

#include "common/base/util/bytes.h"
#include "common/codesign/verify/signature.h"

namespace verify {

Result verifyMachO(const util::Bytes &data, const Options &options);

} // namespace verify

#endif // OSXCROSS_COMMON_CODESIGN_VERIFY_MACHO_H
