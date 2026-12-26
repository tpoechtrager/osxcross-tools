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

#include "common/crypto/auth/s3-signature.h"

#include <cstdio>
#include <map>

#include "common/base/util/bytes.h"
#include "common/base/util/civil-time.h"
#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/crypto/kdf.h"

namespace auth {

namespace {

const char *const Algorithm = "AWS4-HMAC-SHA256";

// "20130524T000000Z"
std::string formatTime(int64_t seconds) {
  const util::CivilTime time = util::toCivilTime(seconds);
  char text[64];
  snprintf(text, sizeof(text), "%04d%02d%02dT%02d%02d%02dZ",
           static_cast<int>(time.year), time.month, time.day, time.hour,
           time.minute, time.second);
  return text;
}

crypto::Bytes hmac(const crypto::Bytes &key, const std::string &text) {
  return crypto::hmac(crypto::getBackend(), crypto::SHA256, key,
                      util::toBytes(text));
}

// The value without blanks around it, and with one space for each run of
// spaces in it.
std::string normalizeValue(const std::string &value) {
  std::string out;

  for (char c : util::trimBlanks(value)) {
    if (c != ' ' || out.empty() || out.back() != ' ')
      out += c;
  }

  return out;
}

} // unnamed namespace

std::string encodeS3Path(const std::string &key) {
  static const char Digits[] = "0123456789ABCDEF";
  std::string path = "/";

  for (char c : key) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' ||
        c == '~' || c == '/') {
      path += c;
    } else {
      const uint8_t byte = static_cast<uint8_t>(c);
      path += std::string("%") + Digits[byte >> 4] + Digits[byte & 15];
    }
  }

  return path;
}

std::vector<http::Header> signS3Request(const S3Request &request,
                                        const AWSCredentials &credentials,
                                        int64_t time) {
  const std::string timeText = formatTime(time);
  const std::string date = timeText.substr(0, 8);
  std::vector<http::Header> added = {
      {"x-amz-content-sha256", request.bodyHash}, {"x-amz-date", timeText}};

  if (!credentials.sessionToken.empty())
    added.push_back({"x-amz-security-token", credentials.sessionToken});

  // Sorted by their names in lower case.
  std::vector<http::Header> all = request.headers;
  all.insert(all.end(), added.begin(), added.end());
  std::map<std::string, std::string> headers = {{"host", request.host}};

  for (const http::Header &header : all)
    headers[util::asciiLower(header.name)] = normalizeValue(header.value);

  std::string names, lines;

  for (const auto &header : headers) {
    names += (names.empty() ? "" : ";") + header.first;
    lines += header.first + ":" + header.second + "\n";
  }

  // The empty line stands for the query.
  const std::string canonical = request.method + "\n" + request.path + "\n\n" +
                                lines + "\n" + names + "\n" +
                                request.bodyHash;
  const std::string scope = date + "/" + request.region + "/s3/aws4_request";
  const std::string text =
      std::string(Algorithm) + "\n" + timeText + "\n" + scope + "\n" +
      util::toHex(crypto::hash(crypto::SHA256, util::toBytes(canonical)));

  crypto::Bytes key = util::toBytes("AWS4" + credentials.secretAccessKey);

  for (const std::string &part :
       {date, request.region, std::string("s3"), std::string("aws4_request")})
    key = hmac(key, part);

  added.push_back({"Authorization",
                   std::string(Algorithm) + " Credential=" +
                       credentials.accessKeyID + "/" + scope +
                       ",SignedHeaders=" + names + ",Signature=" +
                       util::toHex(hmac(key, text))});
  return added;
}

} // namespace auth
