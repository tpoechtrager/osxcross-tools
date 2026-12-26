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

#ifndef OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_CHECK_H
#define OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_CHECK_H

// Checking a program, a bundle or a directory for distribution with
// Developer ID.

#include <string>

#include "common/codesign/distribution/report.h"
#include "common/codesign/verify/cms.h"

namespace distribution {

// Checks every Mach-O file and every bundle at or below 'path' and adds the
// findings to 'report'. Their paths begin with 'path'. Symbolic links below
// it are not followed. Fails, with a message that names the file, if
// something cannot be read; what the rules say about the files is no
// failure. 'isAppleRoot' is for tests with certificates of their own.
bool check(const std::string &path, Report &report, std::string &error,
           const verify::RootPredicate &isAppleRoot =
               requirements::isAppleRoot);

} // namespace distribution

#endif // OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_CHECK_H
