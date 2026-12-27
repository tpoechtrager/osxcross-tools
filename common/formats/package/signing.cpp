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

#include "common/formats/package/signing.h"

#include "common/base/http/http.h"
#include "common/base/platform/platform.h"
#include "common/crypto/cms/timestamp-client.h"

namespace package {

namespace {

// The time-stamp authority that productsign uses (as codesign does: the
// authority of the token in a package of productsign was not named).
const char *const DefaultTimestampURL = "http://timestamp.apple.com/ts01";
const double TimestampTimeoutSeconds = 15;

const char *describeTimestamp(cms::TimestampOutcome outcome) {
  switch (outcome) {
  case cms::TIMESTAMP_OK:
    return "";
  case cms::TIMESTAMP_TIMED_OUT:
    return "the timestamp service did not answer in time";
  case cms::TIMESTAMP_REJECTED:
  case cms::TIMESTAMP_TOKEN_WRONG_NONCE:
    return "the timestamp request was rejected";
  case cms::TIMESTAMP_TOKEN_UNTRUSTED:
    return "the timestamp is not trusted";
  case cms::TIMESTAMP_TOKEN_BAD_TIME:
  case cms::TIMESTAMP_TOKEN_BAD_ALGORITHM:
  case cms::TIMESTAMP_TOKEN_WRONG_IMPRINT:
    return "the timestamp is not valid";
  default:
    return "the timestamp service is not available";
  }
}

// The one place that chooses the time-stamp authority and connects to it.
bool makeTimestamper(const SigningRequest &request,
                     cms::Timestamper &timestamper, std::string &error) {
  std::string text = DefaultTimestampURL;

  if (request.timestampVariable)
    platform::getEnvironment(request.timestampVariable, text);

  if (!request.timestampURL.empty())
    text = request.timestampURL;

  http::URL url;

  // Without a connector, the program takes no https URL.
  http::Connector *const connector = request.connector;

  if (!http::parseURL(text, url) || (url.secure && !connector)) {
    error = "only HTTP timestamp URLs are supported";
    return false;
  }

  if (url.secure && !connector->isAvailable(error)) {
    error = "https is not possible: " + error;
    return false;
  }

  // DigiCert and Sectigo refuse a request that names the policy.
  const bool apple = text == DefaultTimestampURL;

  timestamper = [url, apple, connector](const util::Bytes &signature,
                                        util::Bytes &token,
                                        std::string &message) {
    std::string detail;
    const cms::TimestampOutcome outcome = cms::requestTimestamp(
        url, crypto::SHA256, signature, TimestampTimeoutSeconds, token, detail,
        /*withPolicy=*/apple, connector);
    message = describeTimestamp(outcome);

    if (outcome == cms::TIMESTAMP_UNAVAILABLE && url.secure && !detail.empty())
      message += ": " + detail;

    return outcome == cms::TIMESTAMP_OK;
  };

  return true;
}

} // unnamed namespace

void applyTimestampOption(const std::string &value, bool hasValue,
                          SigningRequest &request) {
  request.timestamp = !hasValue || value != "none";
  request.timestampURL =
      hasValue && request.timestamp ? value : std::string();
}

bool InstallerSigning::prepare(const SigningRequest &request,
                               std::string &error) {
  if (!identity::findInstallerIdentity(request.identity, signer, error))
    return false;

  inputs.clear();

  for (const std::string &path : signer.filesRead)
    addFile(path, inputs);

  settings = archive::XarSignSettings();
  settings.identity = &signer.identity;
  settings.signingTime = request.signingTime;
  return !request.timestamp ||
         makeTimestamper(request, settings.timestamper, error);
}

} // namespace package
