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

#ifndef OSXCROSS_CODESIGN_CMS_CMS_H
#define OSXCROSS_CODESIGN_CMS_CMS_H

// The CMS signature of a code signature (RFC 5652): SignedData over the
// first CodeDirectory as detached content, with the signer's certificate
// chain and the signed attributes that Apple's codesign writes: content
// type, signing time, message digest, and the CDHashes of all
// CodeDirectories as a property list (1.2.840.113635.100.9.1) and as
// (algorithm, hash) pairs (1.2.840.113635.100.9.2). A time-stamp token
// (RFC 3161) of the signature value can follow as an unsigned attribute.

#include <cstdint>
#include <string>
#include <vector>

#include "util/bytes.h"
#include "x509/x509.h"

namespace cms {

struct CodeDirectoryHash {
  uint8_t hashType;  // of the CodeDirectory
  util::Bytes hash;  // its full hash with that type
};

// SignedData with SHA-256 as the digest. 'content' is the first
// CodeDirectory; 'hashes' has an entry for each CodeDirectory, the first
// one first. 'signingTime' is in seconds since 1970.
bool sign(const x509::Identity &identity, const util::Bytes &content,
          const std::vector<CodeDirectoryHash> &hashes, int64_t signingTime,
          util::Bytes &der, std::string &error);

struct SignedData {
  SignedData() : signingTime(0), timestamp(0) {}

  std::vector<x509::Certificate> certificates; // in the order of the CMS
  std::vector<x509::Certificate> chain; // the signer and its issuers
  int64_t signingTime;                  // 0 if there is none
  // The time of the time-stamp token in the unsigned attributes of the
  // signer, 0 if there is none. Only verify() checks the token.
  int64_t timestamp;
  std::vector<util::Bytes> cdHashes;    // of the property list attribute
};

// Reads SignedData without checking it, for codesign -d.
bool parse(const util::Bytes &der, SignedData &data, std::string &error);

// Checks the signature of the signer over the signed attributes, the
// message digest of 'content', the signatures of the chain and a
// time-stamp token. Unsigned attributes other than a time-stamp token
// fail, as with Apple's codesign. Trust in the root is not checked; that
// is what requirements are for.
bool verify(const util::Bytes &der, const util::Bytes &content,
            SignedData &data, std::string &error);

// The result of checking a time-stamp token. Apple's codesign reports
// most of them with a message of their own when it signs.
enum TimestampStatus {
  TIMESTAMP_VALID,
  TIMESTAMP_MALFORMED,
  // The authority's signature over the TSTInfo does not match, or its
  // certificate is not in the token.
  TIMESTAMP_BAD_SIGNATURE,
  // The chain of the authority is broken, or its certificate lacks the
  // extended key usage timeStamping.
  TIMESTAMP_UNTRUSTED,
  TIMESTAMP_WRONG_NONCE,
  // The time is outside the validity of the authority's certificate.
  TIMESTAMP_BAD_TIME,
  // The message imprint is neither SHA-1 nor SHA-256.
  TIMESTAMP_BAD_ALGORITHM,
  // The message imprint is not the hash of the signature.
  TIMESTAMP_WRONG_IMPRINT
};

struct TimestampToken {
  TimestampToken() : time(0) {}

  int64_t time; // genTime in seconds since 1970, without fractions
  std::vector<x509::Certificate> chain; // the authority and its issuers
};

// Checks a TimeStampToken (RFC 3161, 2.4.2) for 'signature', the
// signature value of a signer, in the order of Apple's codesign: the
// authority's signature, its chain, the nonce, the time, the message
// imprint. 'nonce' is the one of the request, unsigned without leading
// zeros; empty to leave it unchecked.
TimestampStatus verifyTimestampToken(const util::Bytes &token,
                                     const util::Bytes &signature,
                                     const util::Bytes &nonce,
                                     TimestampToken &result,
                                     std::string &error);

} // namespace cms

#endif // OSXCROSS_CODESIGN_CMS_CMS_H
