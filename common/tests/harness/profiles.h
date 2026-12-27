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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_PROFILES_H
#define OSXCROSS_COMMON_TESTS_HARNESS_PROFILES_H

// Provisioning profiles of tests/scripts/mkprofile.py, signed with the PKI of
// makeApplePKI().

#include <string>
#include <vector>

namespace harness {

// Writes ut::tmpDir()/<name> and returns the path. The profile is one of the
// team TEAM123456; 'options' go to mkprofile.py. 'signer' is the kind of the
// signer in 'pki': "ios-profile-signing" or "mac-profile-signing".
std::string makeProfile(const std::string &pki, const std::string &name,
                        const std::vector<std::string> &options,
                        const std::string &signer = "ios-profile-signing");

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_PROFILES_H
