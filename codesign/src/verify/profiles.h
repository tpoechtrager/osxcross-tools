/***********************************************************************
 *  OSXCross codesign                                                   *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_VERIFY_PROFILES_H
#define OSXCROSS_CODESIGN_VERIFY_PROFILES_H

// --check-profiles: whether the provisioning profiles in a bundle fit its
// signed code. The rules are in common/codesign/profile/.

#include <string>

#include "common/codesign/profile/profile.h"
#include "common/codesign/verify/signature.h"

namespace verify {

// The trust of the profiles: Apple's roots. Tests build a program with theirs.
profile::TrustSettings getProfileTrust();

// Checks the code in the bundle at 'path', whose signature the caller has
// verified with 'options'. 'bundleVersion' is that of --bundle-version.
// Prints the problems to standard error, and with 'verbose' a line for each
// profile. False if there is a problem.
bool checkProfiles(const std::string &path, const std::string &bundleVersion,
                   const Options &options, bool verbose);

} // namespace verify

#endif // OSXCROSS_CODESIGN_VERIFY_PROFILES_H
