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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_TIMESTAMP_ROOTS_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_TIMESTAMP_ROOTS_H

// The time-stamp services of other vendors than Apple whose tokens are
// trusted for the signatures of packages: DigiCert and Sectigo, which
// Apple's pkgutil shows as trusted. They are no anchors for signers.

#include <vector>

#include "common/formats/archive/xar-signature.h"

namespace archive {

// For XarTrust::otherTimestamps.
std::vector<XarTimestampService> getOtherTimestampServices();

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_TIMESTAMP_ROOTS_H
