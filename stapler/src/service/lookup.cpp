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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#include "service/lookup.h"

#include <algorithm>
#include <chrono>

#include "common/base/json/json.h"
#include "common/base/util/build-info.h"
#include "common/base/util/text.h"
#include "common/tls/tls.h"

namespace service {

namespace {

const char *const Host = "api.apple-cloudkit.com";
const char *const Path = "/database/1/com.apple.gk.ticket-delivery/"
                         "production/public/records/lookup";
constexpr int TimeoutSeconds = 60;
// A ticket has 21 bytes for each file that it names, so this is room for
// some hundred thousand of them.
constexpr size_t MaxAnswerSize = 16u << 20;
// The record has a few dozen values.
constexpr size_t MaxAnswerValues = 1000;

// A code of CloudKit such as "NOT_FOUND"; other texts of the server are not
// printed.
bool isErrorCode(const std::string &text) {
  return !text.empty() && text.size() <= 64 &&
         std::all_of(text.begin(), text.end(), [](char c) {
           return (c >= 'A' && c <= 'Z') || c == '_';
         });
}

bool readTicketFromAnswer(const std::string &text,
                          const std::string &recordName, util::Bytes &ticket,
                          std::string &error) {
  json::Value answer;
  error = "the answer of the ticket service cannot be read";

  if (!json::parse(text, answer, MaxAnswerValues) ||
      answer["records"].size() != 1)
    return false;

  const json::Value &record = answer["records"][0];

  if (record["recordName"].string != recordName)
    return false;

  const std::string &code = record["serverErrorCode"].string;

  if (code == "NOT_FOUND") {
    error = "Apple has no ticket for this software; it has to be notarized "
            "first";
    return false;
  }

  if (!code.empty()) {
    if (isErrorCode(code))
      error = "the ticket service answered with the error " + code;

    return false;
  }

  const json::Value &value = record["fields"]["signedTicket"]["value"];
  std::string decoded;

  if (!value.isString() || !util::decodeBase64(value.string, decoded) ||
      decoded.empty())
    return false;

  ticket = util::toBytes(decoded);
  return true;
}

} // unnamed namespace

http::Result send(const http::Request &request, http::Response &response,
                  std::string &error) {
  return http::send(request, &tls::getConnector(),
                    http::Clock::now() + std::chrono::seconds(TimeoutSeconds),
                    response, error);
}

std::string makeRecordName(crypto::HashAlgorithm algorithm,
                           const util::Bytes &hash) {
  return std::string(algorithm == crypto::SHA1 ? "2/1/" : "2/2/") +
         util::toHex(hash).substr(0, 40);
}

bool lookupTicket(const item::Trust &trust, const std::string &recordName,
                  util::Bytes &ticket, std::string &error) {
  http::Request request;
  request.method = "POST";
  request.url.secure = true;
  request.url.host = Host;
  request.url.port = "443";
  request.url.path = Path;
  request.url.hostHeader = Host;
  request.headers = {{"Content-Type", "application/json"},
                     {"User-Agent", "stapler/" + util::getShortCommit()}};
  request.body = util::toBytes("{\"records\":[{\"recordName\":\"" +
                               recordName + "\"}]}");
  request.maxResponseSize = MaxAnswerSize;
  http::Response response;

  if (trust.send(request, response, error) != http::RESULT_OK) {
    error = "cannot ask Apple's ticket service: " + error;
    return false;
  }

  if (response.status != 200) {
    error = "the ticket service answered with the HTTP status " +
            std::to_string(response.status);
    return false;
  }

  return readTicketFromAnswer(util::toString(response.body), recordName,
                              ticket, error);
}

} // namespace service
