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

#ifndef OSXCROSS_NOTARYTOOL_SERVICE_CLIENT_H
#define OSXCROSS_NOTARYTOOL_SERVICE_CLIENT_H

// Requests to Apple's Notary API, as its documentation describes them:
// https://developer.apple.com/documentation/notaryapi

#include <string>
#include <vector>

#include "common/base/http/http.h"
#include "common/base/json/json.h"
#include "common/crypto/auth/s3-signature.h"
#include "service/clock.h"
#include "service/failure.h"
#include "service/log.h"
#include "service/login.h"

namespace service {

struct Submission {
  std::string id;
  std::string name;
  std::string createdDate;
  std::string status; // "In Progress", "Accepted", "Invalid", "Rejected"
};

// What the service gives for the upload of a new submission.
struct UploadTicket {
  std::string id;
  auth::AWSCredentials credentials; // for 12 hours
  std::string bucket;
  std::string object;
};

// Whether the text has the form of a UUID, as the identifiers have.
bool isUUID(const std::string &text);

class Client {
public:
  Client(Login &login, Clock &clock, Log &log)
      : login(login), clock(clock), log(log) {}

  // Announces a file with this name and SHA-256 (in hexadecimal). 'webhook'
  // may be empty. There is only one attempt, because each one that reaches the
  // service makes a submission.
  bool createSubmission(const std::string &name, const std::string &hash,
                        const std::string &webhook, UploadTicket &ticket,
                        Failure &failure);

  // Tries again a few times if the failure is temporary.
  bool getSubmission(const std::string &id, Submission &submission,
                     Failure &failure);

  // The same with one attempt, for a caller that asks again and again.
  // 'timeoutSeconds' is also the limit if the login has to be renewed.
  bool pollSubmission(const std::string &id, double timeoutSeconds,
                      Submission &submission, Failure &failure);

  // The signed address of the log of a submission. Who has it can read the
  // log, so it must not be shown.
  bool getLogAddress(const std::string &id, http::URL &address,
                     Failure &failure);

  // The last 100 submissions of the team, the newest first.
  bool getHistory(std::vector<Submission> &submissions, Failure &failure);

private:
  // A request to Apple's server, with the token.
  bool send(const std::string &method, const std::string &path,
            const std::string &body, http::Clock::time_point deadline,
            json::Value &answer, Failure &failure);
  // GET with several attempts.
  bool get(const std::string &path, json::Value &answer, Failure &failure);
  bool explain(const std::string &path, const http::Response &response,
               Failure &failure) const;

  Login &login;
  Clock &clock;
  Log &log;
};

} // namespace service

#endif // OSXCROSS_NOTARYTOOL_SERVICE_CLIENT_H
