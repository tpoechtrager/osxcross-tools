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

#ifndef OSXCROSS_NOTARYTOOL_SERVICE_LOGIN_H
#define OSXCROSS_NOTARYTOOL_SERVICE_LOGIN_H

#include <cstdint>
#include <string>

#include "common/crypto/crypto.h"
#include "service/clock.h"
#include "service/log.h"

namespace service {

// A key of the App Store Connect API and the tokens that it signs. Neither
// the key nor a token is ever a part of an error.
class Login {
public:
  Login(Clock &clock, Log &log) : clock(clock), log(log), renewalTime(0) {}

  // Reads the private key, a file in PEM as Apple gives it (.p8). 'issuer' is
  // empty for the key of a person.
  bool load(const std::string &path, const std::string &keyID,
            const std::string &issuer, std::string &error);

  // The current token, a new one if the last one ends soon.
  bool getToken(std::string &token, std::string &error);

  // Makes the next getToken() return a new token.
  void renew() { token.clear(); }

private:
  Clock &clock;
  Log &log;
  crypto::ECPrivateKey key;
  std::string keyID;
  std::string issuer;
  std::string token;
  int64_t creationTime = 0;
  int64_t renewalTime;
};

} // namespace service

#endif // OSXCROSS_NOTARYTOOL_SERVICE_LOGIN_H
