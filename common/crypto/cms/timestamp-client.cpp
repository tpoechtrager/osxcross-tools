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

#include "common/crypto/cms/timestamp-client.h"

#include "common/base/platform/platform.h"
#include "common/crypto/cms/cms.h"

namespace cms {

TimestampOutcome requestTimestamp(const http::URL &url,
                                  crypto::HashAlgorithm imprint,
                                  const util::Bytes &signature,
                                  double timeoutSeconds, util::Bytes &token,
                                  std::string &detail, bool withPolicy,
                                  http::Connector *connector) {
  util::Bytes nonce(8);
  token.clear();
  detail.clear();

  if (!platform::getRandomBytes(nonce.data(), nonce.size()))
    return TIMESTAMP_NO_RANDOM;

  http::Response response;

  switch (http::post(url, "application/timestamp-query",
                     makeTimestampRequest(signature, nonce, imprint,
                                          withPolicy),
                     timeoutSeconds, response, detail, connector)) {
  case http::RESULT_OK:
    break;
  case http::RESULT_TIMED_OUT:
    return TIMESTAMP_TIMED_OUT;
  case http::RESULT_FAILED:
  case http::RESULT_CUT_OFF:
  case http::RESULT_UNTRUSTED:
    return TIMESTAMP_UNAVAILABLE;
  }

  int64_t status = 0;

  if (response.status != 200) {
    detail = "the server answered with the HTTP status " +
             std::to_string(response.status);
    return TIMESTAMP_UNAVAILABLE;
  }

  if (!parseTimestampResponse(response.body, status, token)) {
    detail = "the answer of the server is not a timestamp";
    return TIMESTAMP_UNAVAILABLE;
  }

  // PKIStatus (RFC 3161, 2.4.2): 0 granted, 1 grantedWithMods.
  switch (status) {
  case 0:
  case 1:
    break;
  case 2:
    return TIMESTAMP_REJECTED;
  case 3:
    return TIMESTAMP_WAITING;
  case 4:
    return TIMESTAMP_REVOCATION_WARNING;
  case 5:
    return TIMESTAMP_REVOCATION_NOTIFICATION;
  default:
    return TIMESTAMP_UNKNOWN_STATUS;
  }

  if (token.empty())
    return TIMESTAMP_NO_TOKEN;

  TimestampToken checked;

  switch (verifyTimestampToken(token, signature, nonce, checked, detail)) {
  case TIMESTAMP_VALID:
    return TIMESTAMP_OK;
  case cms::TIMESTAMP_MALFORMED:
    return TIMESTAMP_TOKEN_MALFORMED;
  case cms::TIMESTAMP_BAD_SIGNATURE:
    return TIMESTAMP_TOKEN_BAD_SIGNATURE;
  case cms::TIMESTAMP_UNTRUSTED:
    return TIMESTAMP_TOKEN_UNTRUSTED;
  case cms::TIMESTAMP_WRONG_NONCE:
    return TIMESTAMP_TOKEN_WRONG_NONCE;
  case cms::TIMESTAMP_BAD_TIME:
    return TIMESTAMP_TOKEN_BAD_TIME;
  case cms::TIMESTAMP_BAD_ALGORITHM:
    return TIMESTAMP_TOKEN_BAD_ALGORITHM;
  case cms::TIMESTAMP_WRONG_IMPRINT:
    return TIMESTAMP_TOKEN_WRONG_IMPRINT;
  }

  return TIMESTAMP_TOKEN_MALFORMED;
}

} // namespace cms
