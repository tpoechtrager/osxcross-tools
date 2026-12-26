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

#include "common/crypto/auth/jwt.h"

#include "common/base/json/json.h"
#include "common/base/util/bytes.h"
#include "common/base/util/text.h"

namespace auth {

namespace {

// Base64 with the alphabet for URLs and without padding (RFC 7515, 2).
std::string encodeBase64URL(const std::string &data) {
  std::string text = util::encodeBase64(data);
  text.erase(text.find_last_not_of('=') + 1);

  for (char &c : text) {
    if (c == '+')
      c = '-';
    else if (c == '/')
      c = '_';
  }

  return text;
}

} // unnamed namespace

bool makeJWT(const crypto::ECPrivateKey &key, const std::string &keyID,
             const plist::Value &claims, std::string &token,
             std::string &error) {
  if (key.curve != crypto::P256) {
    error = "ES256 needs a key of the curve P-256";
    return false;
  }

  plist::Value header = plist::makeDict();
  header.set("alg", plist::makeString("ES256"));
  header.set("kid", plist::makeString(keyID));
  header.set("typ", plist::makeString("JWT"));
  const std::string input = encodeBase64URL(json::writeCompact(header)) + "." +
                            encodeBase64URL(json::writeCompact(claims));
  const crypto::Bytes digest =
      crypto::hash(crypto::SHA256, input.data(), input.size());
  crypto::Bytes signature;

  // JWS takes r || s as the backend returns it, not the DER form.
  if (!crypto::getBackend().signECDSA(key, crypto::SHA256, digest.data(),
                                      digest.size(), signature, error))
    return false;

  token = input + "." + encodeBase64URL(util::toString(signature));
  return true;
}

} // namespace auth
