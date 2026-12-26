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

#ifndef OSXCROSS_COMMON_CODESIGN_TICKET_TICKET_H
#define OSXCROSS_COMMON_CODESIGN_TICKET_TICKET_H

// The tickets of Apple's notary service, as "stapler staple" attaches them:
// at the end of a package (formats/archive/xar-ticket.h) or as the file
// Contents/CodeResources of a bundle. Apple does not document the format;
// what follows was found in tickets of released software. All integers are
// little-endian.
//
//   "s8ch", u32 version (1), u32 size of the certificates,
//   u32 size of the payload
//   the certificates: a DER SEQUENCE of the signer and its issuer
//   the payload:
//     "g8tk", u16 version (2), u16 size of a hash (20), u32 number of
//     entries, u32 (0), u64 time in seconds since 1970
//     the entries: u8 type of the hash (1 SHA-1, 2 SHA-256), then the hash,
//     cut to its size
//   the signature: ECDSA with SHA-256 (DER) of everything before it, and up
//   to 15 zero bytes
//
// The entries are the CDHashes of the signed code. For a package, one of
// them is the SHA-1 of its compressed table of contents.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/crypto/x509/x509.h"

namespace ticket {

struct Entry {
  Entry() : algorithm(crypto::UNKNOWN_HASH_ALGORITHM) {}

  // UNKNOWN_HASH_ALGORITHM for a type that is not known.
  crypto::HashAlgorithm algorithm;
  util::Bytes hash;
};

struct Ticket {
  Ticket() : time(0) {}

  int64_t time; // when the ticket was made, in seconds since 1970
  std::vector<Entry> entries;
  std::vector<x509::Certificate> certificates; // the signer first
  util::Bytes signedData;
  util::Bytes signature; // DER
};

// Reads a ticket without checking its signature.
bool parse(const util::Bytes &data, Ticket &ticket, std::string &error);

// Checks the signature of the ticket and that its signer is that of Apple's
// notary service, under one of 'roots' (DER), and was valid at the time of
// the ticket. What the ticket says is worth nothing without this check.
bool verify(const Ticket &ticket, const std::vector<util::Bytes> &roots,
            std::string &error);

// Whether the ticket has an entry for 'digest', a whole hash or one cut to
// 20 bytes.
bool contains(const Ticket &ticket, crypto::HashAlgorithm algorithm,
              const util::Bytes &digest);

} // namespace ticket

#endif // OSXCROSS_COMMON_CODESIGN_TICKET_TICKET_H
