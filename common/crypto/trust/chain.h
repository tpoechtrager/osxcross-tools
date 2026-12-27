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
  Policy()
      : time(0), allowExpired(false), ignoreValidity(false),
        signerKeyUsage(x509::KeyUsageDigitalSignature),
        requireKeyUsage(false), allowCASigner(false),
        intermediatesNeedPurpose(false) {}

  // The time in seconds since 1970 at which every certificate of the path,
  // the anchor included, must be valid.
  int64_t time;
  // Accept a signer and intermediates that have expired at 'time', for a
  // signature without a trustworthy time of signing. A certificate that is
  // not yet valid still fails, the anchor must still be valid, and each
  // certificate must begin within the validity of its issuer.
  bool allowExpired;
  // Check no validity period at all, also not that of the anchor; 'time'
  // and 'allowExpired' then have no effect. For a signature without a
  // trustworthy time of signing under anchors that say who signed and are
  // not trusted.
  bool ignoreValidity;
  // The signer must have an extendedKeyUsage with this OID (an empty
  // string accepts any signer, for tests of the other checks).
  std::string extendedKeyUsage;
  // The purpose that an issuer with an extendedKeyUsage must allow; empty
  // for 'extendedKeyUsage'. Needed when the signer has a sub-purpose.
  std::string issuerExtendedKeyUsage;
  // The bits of the keyUsage extension of which the signer needs one, and
  // whether it must have the extension.
  uint16_t signerKeyUsage;
  bool requireKeyUsage;
  // Accept a signer that is a certification authority, and one that is
  // itself an anchor, such as a self-signed certificate.
  bool allowCASigner;
  // Every intermediate must have an extendedKeyUsage that allows the
  // purpose, instead of none.
  bool intermediatesNeedPurpose;
  // Extensions the signer and each intermediate must have, such as the
  // OIDs by which Apple marks the kind of a certificate. The extensions
  // in these lists may also be critical.
  std::vector<std::string> signerExtensions;
  std::vector<std::string> intermediateExtensions;
  // Every certificate may have critical extensions below this OID, such as
  // "1.2.3" for "1.2.3.4". Empty for none.
  std::string knownExtensionArc;
  // If not empty, every intermediate must be one of these certificates,
  // by the lower-case hexadecimal SHA-256 of its DER encoding. For
  // intermediates that carry no marker extension.
  std::vector<std::string> intermediateFingerprints;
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
