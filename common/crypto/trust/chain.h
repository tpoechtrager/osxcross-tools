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

#ifndef OSXCROSS_COMMON_CRYPTO_TRUST_CHAIN_H
#define OSXCROSS_COMMON_CRYPTO_TRUST_CHAIN_H

// Certificate path validation (RFC 5280, 6) against a fixed set of trust
// anchors, for signatures whose signer must be authorized for one purpose,
// such as Apple's software update signatures of XAR archives.
//
// Supported: issuer name and signature, validity at one given time,
// basicConstraints (cA and pathLenConstraint), keyUsage and an extended
// key usage of the signer. Rejected: unknown critical extensions, such as
// name constraints and policy constraints. Not done: revocation (CRL and
// OCSP need the network), policy mapping.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/x509/x509.h"

namespace trust {

struct Policy {
  Policy() : time(0) {}

  // The time in seconds since 1970 at which every certificate of the path,
  // the anchor included, must be valid.
  int64_t time;
  // The signer must have an extendedKeyUsage with this OID (an empty
  // string accepts any signer, for tests of the other checks).
  std::string extendedKeyUsage;
  // Extensions the signer and each intermediate must have, such as the
  // OIDs by which Apple marks the kind of a certificate. The extensions
  // in these lists may also be critical.
  std::vector<std::string> signerExtensions;
  std::vector<std::string> intermediateExtensions;
};

// Builds a path from 'signer' through 'untrusted' (in any order, may
// contain unrelated certificates and copies of an anchor) to one of
// 'anchors' and checks it. An anchor is identified by its whole DER
// encoding only; a certificate of 'untrusted' with the name of an anchor
// is not one. On success 'path' is the signer, the intermediates and the
// anchor, in this order. Fails with a message that names the certificate
// and the reason if no path passes; with several candidates, the message
// is that of the last one tried.
bool verifyChain(const x509::Certificate &signer,
                 const std::vector<x509::Certificate> &untrusted,
                 const std::vector<util::Bytes> &anchors,
                 const Policy &policy,
                 std::vector<x509::Certificate> &path, std::string &error);

} // namespace trust

#endif // OSXCROSS_COMMON_CRYPTO_TRUST_CHAIN_H
