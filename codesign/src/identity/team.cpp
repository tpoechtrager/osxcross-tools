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

// The team ID of a signature. In a file of its own, because the tests replace
// it to give signatures of their certificates a team.

#include "identity/identity.h"

#include "common/codesign/verify/cms.h"

namespace identity {

std::string CertificateSigner::getTeamID() const {
  // Apple's codesign takes the team ID only from Apple's developer
  // certificates.
  const auto team = identity.chain.front().subject.find("OU");
  return team == identity.chain.front().subject.end() ||
                 !verify::isAppleDeveloperChain(identity.chain)
             ? std::string()
             : team->second;
}

} // namespace identity
