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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_APPLE_ROOTS_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_APPLE_ROOTS_H

// The Apple root certificates that the signatures of XIP and package
// archives are checked against, built into the program from
// formats/third_party/apple-roots/manifest.txt. The build checked each
// against the SHA-256 pinned there; nothing is read at run time.

#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace archive {

struct AppleRootCertificate {
  std::string fileName; // as in the manifest
  util::Bytes der;
};

std::vector<AppleRootCertificate> getAppleRootCertificates();

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_APPLE_ROOTS_H
