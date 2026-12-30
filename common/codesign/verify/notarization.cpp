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

#include "common/codesign/verify/notarization.h"

#include "common/base/util/text.h"
#include "common/codesign/verify/directory.h"

namespace verify {

namespace {

// The CDHash of a CodeDirectory blob is in the ticket. False also for a hash
// type that a ticket cannot name.
bool isNamed(const ticket::Ticket &ticket,
             const signature::CodeDirectory &directory,
             const util::Bytes &blob) {
  if (directory.hashType != signature::HashTypeSHA1 &&
      directory.hashType != signature::HashTypeSHA256)
    return false;

  return ticket::contains(
      ticket, signature::getHashAlgorithm(directory.hashType),
      signature::getCDHash(blob, directory.hashType));
}

} // unnamed namespace

bool checkTicketCoverage(const ticket::Ticket &ticket,
                         const std::vector<VerifiedCode> &verified,
                         std::vector<std::string> &unnamed,
                         std::string &error) {
  if (verified.empty()) {
    error = "there is no signature for the ticket to name";
    return false;
  }

  for (const VerifiedCode &code : verified) {
    const signature::EmbeddedSignature &embedded = code.getSignature();
    util::Bytes blob;
    const signature::CodeDirectory &best = getBestDirectory(embedded, &blob);

    if (best.hashType != signature::HashTypeSHA1 &&
        best.hashType != signature::HashTypeSHA256) {
      error = "a ticket cannot name the hash type " +
              std::to_string(best.hashType) + " of the code";
      return false;
    }

    if (!isNamed(ticket, best, blob)) {
      error = "the ticket is not for this code (CDHash " +
              util::toHex(signature::getCDHash(blob, best.hashType))
                  .substr(0, 40) +
              ")";
      return false;
    }

    for (size_t i = 0; i < embedded.directories.size(); ++i) {
      if (&embedded.directories[i] != &best &&
          !isNamed(ticket, embedded.directories[i],
                   embedded.directoryBlobs[i]))
        unnamed.push_back("the ticket does not name the CodeDirectory with "
                          "the CDHash " +
                          util::toHex(signature::getCDHash(
                                          embedded.directoryBlobs[i],
                                          embedded.directories[i].hashType))
                              .substr(0, 40));
    }
  }

  return true;
}

} // namespace verify
