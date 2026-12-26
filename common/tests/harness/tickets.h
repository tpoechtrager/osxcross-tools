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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_TICKETS_H
#define OSXCROSS_COMMON_TESTS_HARNESS_TICKETS_H

// Tickets in the format of Apple's notary service (codesign/ticket/), signed
// by certificates of the openssl tool.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"

namespace harness {

struct TicketAuthority {
  std::string root; // the path of the root, in PEM
  util::Bytes rootDER;
  util::Bytes intermediateDER;
  util::Bytes signerDER;
  std::string signerKey; // the path of the key, in PEM
};

extern const char *const TicketSignerExtension;
extern const char *const TicketCAExtension;

// A root, an intermediate and a signer with the marker extensions of Apple's
// (or others, as lines of an openssl extension file), <name>-root.pem and so
// on in ut::tmpDir(). The certificates are valid for 'days' from now on.
TicketAuthority makeTicketAuthority(
    const std::string &name = "ticket",
    const std::string &signerExtension = TicketSignerExtension,
    const std::string &intermediateExtension = TicketCAExtension,
    const std::string &days = "3650");

// The type (1 SHA-1, 2 SHA-256) and the first 20 bytes of a hash.
typedef std::pair<uint8_t, util::Bytes> TicketEntry;

// The payload with the entries.
util::Bytes makeTicketPayload(const std::vector<TicketEntry> &entries,
                              int64_t time);

// The signed ticket of a payload, which need not be a valid one.
util::Bytes signTicket(const TicketAuthority &authority,
                       const util::Bytes &payload);

// What "stapler staple" adds at the end of a package.
util::Bytes makeXarTrailer(const util::Bytes &ticket);

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_TICKETS_H
