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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#include "service/login.h"

#include <cerrno>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/crypto/auth/jwt.h"
#include "common/crypto/x509/x509.h"

namespace service {

namespace {

// Apple refuses tokens that end more than 20 minutes from now. This leaves
// some minutes for a clock that is not exact.
constexpr int64_t TokenLifetime = 15 * 60;
constexpr int64_t RenewalAge = 10 * 60;

} // unnamed namespace

bool Login::load(const std::string &path, const std::string &newKeyID,
                 const std::string &newIssuer, std::string &error) {
  util::Bytes file;

  if (!util::readFile(path, file)) {
    error = "cannot read the key " + util::escape(path) + ": " +
            platform::getErrorMessage(errno);
    return false;
  }

  std::vector<std::pair<std::string, util::Bytes>> blocks;
  x509::PrivateKey privateKey;
  std::string detail;

  if (!x509::parsePEM(util::toString(file), blocks, detail) ||
      blocks.size() != 1 || blocks[0].first != "PRIVATE KEY" ||
      !x509::parsePrivateKey(blocks[0].second, privateKey, detail) ||
      privateKey.type != x509::EC_KEY || privateKey.ec.curve != crypto::P256) {
    error = util::escape(path) + " is not a private key of App Store Connect "
            "(a .p8 file with a P-256 key)";
    return false;
  }

  key = privateKey.ec;
  keyID = newKeyID;
  issuer = newIssuer;
  token.clear();
  return true;
}

bool Login::getToken(std::string &result, std::string &error) {
  const int64_t now = clock.getTime();

  // The clock can also have been set back.
  if (token.empty() || now >= renewalTime || now < creationTime) {
    plist::Value claims = plist::makeDict();

    if (issuer.empty())
      claims.set("sub", plist::makeString("user"));
    else
      claims.set("iss", plist::makeString(issuer));

    claims.set("iat", plist::makeInteger(now));
    claims.set("exp", plist::makeInteger(now + TokenLifetime));
    claims.set("aud", plist::makeString("appstoreconnect-v1"));

    if (!auth::makeJWT(key, keyID, claims, token, error)) {
      error = "cannot sign with the key: " + error;
      return false;
    }

    log.protect(token);
    log.write("made a new token for the key " + keyID);
    creationTime = now;
    renewalTime = now + RenewalAge;
  }

  result = token;
  return true;
}

} // namespace service
