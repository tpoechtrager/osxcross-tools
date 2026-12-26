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
#include "program/message.h"
#include "service/client.h"
#include "service/log.h"
#include "service/login.h"

namespace program {

namespace {

int fail(std::ostream &err, const std::string &text) {
  err << "notarytool: " << text << "\n";
  return 1;
}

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

int runInfo(const Options &options, service::Client &client,
            std::ostream &out, std::ostream &err) {
  service::Submission submission;
  service::Failure failure;

  if (!client.getSubmission(options.operands[0], service::DefaultAttempts,
                            submission, failure))
    return fail(err, failure.text);

  printMessage({"Successfully received submission info",
                {{"createdDate", submission.createdDate},
                 {"id", submission.id},
                 {"name", submission.name},
                 {"status", submission.status}}},
               options.format, out);
  return 0;
}

int runHistory(const Options &options, service::Client &client,
               std::ostream &out, std::ostream &err) {
  std::vector<service::Submission> submissions;
  service::Failure failure;

  if (!client.getHistory(submissions, failure))
    return fail(err, failure.text);

  printHistory(submissions, options.format, out);
  return 0;
}

} // unnamed namespace

int runServiceCommand(const Options &given, service::Clock &clock,
                      std::ostream &out, std::ostream &err) {
  Options options = given;
  std::string error;
  readLoginVariables(options);

  if (options.key.empty() || options.keyID.empty()) {
    fail(err, "a key of App Store Connect is needed: --key and --key-id, and "
              "--issuer for the key of a team");
    return ExitUsage;
  }

  if (options.command != "history" &&
      !service::isUUID(options.operands[0])) {
    fail(err, "'" + util::escape(options.operands[0]) +
                  "' is not the identifier of a submission (a UUID)");
    return ExitUsage;
  }

  if (!tls::getConnector().isAvailable(error))
    return fail(err, "https is not possible: " + error);

  service::Log log(options.verbose ? &err : nullptr);
  service::Login login(clock, log);
  const std::string path = platform::normalizePath(options.key);

  if (!login.load(path, options.keyID, options.issuer, error))
    return fail(err, error);

  checkKeyMode(path, err);
  err << "notarytool: note: this program was tested only with a server of its "
         "own, not with Apple's service\n";
  service::Client client(login, clock, log);

  if (options.command == "info")
    return runInfo(options, client, out, err);

  return runHistory(options, client, out, err);
}

} // namespace program
