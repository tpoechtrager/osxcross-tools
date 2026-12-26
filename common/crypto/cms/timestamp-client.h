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

#ifndef OSXCROSS_COMMON_CRYPTO_CMS_TIMESTAMP_CLIENT_H
#define OSXCROSS_COMMON_CRYPTO_CMS_TIMESTAMP_CLIENT_H

// Asking a time-stamp authority (RFC 3161, over HTTP or HTTPS) for the token
// of a signature value. The tools turn the outcome into the message of the
// Apple tool that they follow, so the messages are not here.

#include "common/base/http/http.h"
#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"

namespace cms {

enum TimestampOutcome {
  TIMESTAMP_OK,
  TIMESTAMP_NO_RANDOM,   // no nonce could be made
  TIMESTAMP_TIMED_OUT,   // the exchange took longer than the timeout
  // The connection failed, or the answer is not HTTP 200 or not a
  // TimeStampResp.
  TIMESTAMP_UNAVAILABLE,
  TIMESTAMP_REJECTED,    // PKIStatus 2
  TIMESTAMP_WAITING,     // PKIStatus 3
  TIMESTAMP_REVOCATION_WARNING,      // PKIStatus 4
  TIMESTAMP_REVOCATION_NOTIFICATION, // PKIStatus 5
  TIMESTAMP_UNKNOWN_STATUS,          // any other PKIStatus
  TIMESTAMP_NO_TOKEN,    // granted, but without a token
  // The outcomes of verifyTimestampToken() (see cms.h).
  TIMESTAMP_TOKEN_MALFORMED,
  TIMESTAMP_TOKEN_BAD_SIGNATURE,
  TIMESTAMP_TOKEN_UNTRUSTED,
  TIMESTAMP_TOKEN_WRONG_NONCE,
  TIMESTAMP_TOKEN_BAD_TIME,
  TIMESTAMP_TOKEN_BAD_ALGORITHM,
  TIMESTAMP_TOKEN_WRONG_IMPRINT
};

// Sends the request for 'signature' to 'url' with a random nonce and checks
// the answer and the token, in the order of Apple's codesign. 'imprint' is
// the hash of the message imprint (SHA-1 or SHA-256). The token is set when
// the authority sent one, also if checking it failed. 'detail' gets the
// reason for TIMESTAMP_UNAVAILABLE, or stays empty. 'withPolicy' asks for the
// policy of Apple's codesign, which other authorities refuse. 'connector' is
// needed for https (see http::send()).
TimestampOutcome requestTimestamp(const http::URL &url,
                                  crypto::HashAlgorithm imprint,
                                  const util::Bytes &signature,
                                  double timeoutSeconds, util::Bytes &token,
                                  std::string &detail,
                                  bool withPolicy = true,
                                  http::Connector *connector = nullptr);

} // namespace cms

#endif // OSXCROSS_COMMON_CRYPTO_CMS_TIMESTAMP_CLIENT_H
