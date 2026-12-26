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

#ifndef OSXCROSS_NOTARYTOOL_TESTS_HARNESS_NOTARY_SERVICE_H
#define OSXCROSS_NOTARYTOOL_TESTS_HARNESS_NOTARY_SERVICE_H

// Running the commands of notarytool that contact Apple with the server of
// tests/scripts/notary-server.py in place of Apple and Amazon.
//
// Nothing in notarytool selects another server. The tests set https_proxy to
// this server and SSL_CERT_FILE to its root certificate. Without a
// NotaryService, https_proxy has a value that the HTTP client refuses, so that
// no test can reach the real servers by mistake.

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "common/tests/harness/script-server.h"
#include "harness/run-notarytool.h"
#include "service/clock.h"

namespace harness {

// The submission of the server.
extern const char *const SubmissionID;

// A clock that jumps instead of waiting. The server gets its time.
class JumpingClock : public service::Clock {
public:
  explicit JumpingClock(const std::string &path) : path(path) {}

  int64_t getTime() override;
  int64_t getSteadyTime() override;
  void sleep(int seconds) override;

  std::vector<int> sleeps; // all calls of sleep()
  int64_t offset = 0;      // to the real time, also that of the server
  int64_t error = 0;       // how much this clock is ahead of the server's

private:
  std::string path;
};

class NotaryService {
public:
  // Starts the server with the answers "<endpoint>=<answer>,...", see
  // notary-server.py. The key is the one of a person if 'issuer' is empty.
  explicit NotaryService(
      const std::vector<std::string> &answers = std::vector<std::string>(),
      const std::string &issuer = "57246542-96fe-1a63-e053-0824d011072a");

  // Runs notarytool with the login in front of the other options. The test
  // fails if the server found a problem or if the output has a secret.
  Result run(const std::vector<std::string> &args);

  // The same without the login.
  Result runPlain(const std::vector<std::string> &args);

  // Calls a function that can reach the server.
  void call(const std::function<void()> &function);

  // The options of the login.
  std::vector<std::string> getLogin() const;

  // The requests since the start, such as "submit 200\nupload 200\n".
  std::string getRequests() const;

  // A file of the server; empty if there is none.
  std::string read(const std::string &name) const;

  std::string dir;
  std::string key; // the path of the private key
  JumpingClock clock;
  bool isTerminal; // of the output, false at first

private:
  std::string issuer;
  std::unique_ptr<ScriptServer> server;
};

// The note that every command has as the first line of its errors.
extern const char *const UntestedNote;

} // namespace harness

#endif // OSXCROSS_NOTARYTOOL_TESTS_HARNESS_NOTARY_SERVICE_H
