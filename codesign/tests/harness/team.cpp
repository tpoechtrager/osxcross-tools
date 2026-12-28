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

// Replaces src/identity/team.cpp in the tests: with CODESIGN_TEST_TEAM, the
// certificates of the test PKI have a team as Apple's do.

#include "identity/identity.h"

#include <cstdlib>

#include "common/codesign/verify/cms.h"

namespace identity {

std::string CertificateSigner::getTeamID() const {
  const auto team = identity.chain.front().subject.find("OU");
  return team == identity.chain.front().subject.end() ||
                 (!getenv("CODESIGN_TEST_TEAM") &&
                  !verify::isAppleDeveloperChain(identity.chain))
             ? std::string()
             : team->second;
}

} // namespace identity
