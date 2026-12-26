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

#ifndef OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_CODE_H
#define OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_CODE_H

// Checking one Mach-O file.

#include <string>

#include "common/base/util/bytes.h"
#include "common/codesign/distribution/report.h"
#include "common/codesign/verify/cms.h"
#include "common/codesign/verify/signature.h"

namespace distribution {

// How the check of a bundle and of single files verify signatures. The
// result does not depend on who made a timestamp; that is a rule of its own.
verify::Options getVerifyOptions();

// Adds what is wrong with each architecture of a Mach-O file to 'report'.
// 'infoPlist' is that of the bundle whose main executable the file is, or
// nullptr. 'isAppleRoot' tells whether a certificate is a root of Apple's.
void checkMachO(const std::string &path, const util::Bytes &data,
                const util::Bytes *infoPlist,
                const verify::RootPredicate &isAppleRoot, Report &report);

} // namespace distribution

#endif // OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_CODE_H
