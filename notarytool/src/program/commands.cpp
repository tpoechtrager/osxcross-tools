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

#include "program/commands.h"

#include "common/base/platform/platform.h"
#include "common/base/util/text.h"
#include "common/tls/tls.h"
#include "program/developer-log.h"
#include "program/message.h"
#include "program/session.h"
#include "program/submit.h"
#include "program/wait.h"
#include "service/login.h"

namespace program {

namespace {

// Fills in the login from the environment, but only if the command line has
// nothing of it: a mixture would hardly be what the user wants.
void readLoginVariables(Options &options) {
  if (!options.key.empty() || !options.keyID.empty() ||
      !options.issuer.empty())
    return;

  platform::getEnvironment("OSXCROSS_TOOLS_NOTARYTOOL_KEY_FILE", options.key);
  platform::getEnvironment("OSXCROSS_TOOLS_NOTARYTOOL_KEY_ID", options.keyID);
  platform::getEnvironment("OSXCROSS_TOOLS_NOTARYTOOL_ISSUER",
                           options.issuer);
}

// Others can sign software in the name of the team with the key.
void checkKeyMode(const std::string &path, std::ostream &err) {
  platform::FileInfo info;

  if (platform::hasFileModes() &&
      platform::getFileInfo(path, /*followLinks=*/true, info) &&
      info.type == platform::FILE_REGULAR && (info.mode & 077))
    err << "notarytool: warning: other users may read the key "
        << util::escape(path) << ". Use chmod 600.\n";
}

int runInfo(const Session &session) {
  service::Submission submission;
  service::Failure failure;

  if (!session.client.getSubmission(session.options.operands[0], submission,
                                    failure))
    return session.fail(failure.text);

  printMessage({"Successfully received submission info",
                {{"createdDate", submission.createdDate},
                 {"id", submission.id},
                 {"name", submission.name},
                 {"status", submission.status}}},
               session.options.format, session.out);
  return 0;
}

int runHistory(const Session &session) {
  std::vector<service::Submission> submissions;
  service::Failure failure;

  if (!session.client.getHistory(submissions, failure))
    return session.fail(failure.text);

  printHistory(submissions, session.options.format, session.out);
  return 0;
}

} // unnamed namespace

int runServiceCommand(const Options &given, service::Clock &clock,
                      bool isTerminal, std::ostream &out, std::ostream &err) {
  Options options = given;
  std::string error;
  service::Log log(options.verbose ? &err : nullptr);
  service::Login login(clock, log);
  service::Client client(login, clock, log);
  const Session session = {options, client, clock, log,
                           out,     err,    isTerminal};
  const std::string &command = options.command;
  readLoginVariables(options);

  if (options.key.empty() || options.keyID.empty()) {
    session.fail("a key of App Store Connect is needed: --key and --key-id, "
                 "and --issuer for the key of a team");
    return ExitUsage;
  }

  if (command != "history" && command != "submit" &&
      !service::isUUID(options.operands[0])) {
    session.fail("'" + util::escape(options.operands[0]) +
                 "' is not the identifier of a submission (a UUID)");
    return ExitUsage;
  }

  if (!tls::getConnector().isAvailable(error))
    return session.fail("https is not possible: " + error);

  const std::string path = platform::normalizePath(options.key);

  if (!login.load(path, options.keyID, options.issuer, error))
    return session.fail(error);

  checkKeyMode(path, err);
  err << "notarytool: note: this program was tested only with a server of its "
         "own, not with Apple's service\n";

  if (command == "submit")
    return runSubmit(session);

  if (command == "info")
    return runInfo(session);

  if (command == "wait")
    return waitAndPrint(session, options.operands[0]);

  if (command == "log")
    return runLog(session);

  return runHistory(session);
}

} // namespace program
