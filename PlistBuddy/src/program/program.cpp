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
 *  exception for OpenSSL; see PlistBuddy/COPYING.               *
 ***********************************************************************/

#include "program/program.h"

#include <ostream>

#include "command/execute.h"
#include "common/base/util/build-info.h"
#include "program/options.h"

namespace program {

namespace {

const char *const Usage =
    "Usage: PlistBuddy [-cxh] <file.plist>\n"
    "    -c \"<command>\"  run the command; several run in their order\n"
    "    -x              print XML property lists\n"
    "    -h              print the commands\n"
    "    --version       show the version of the build\n";

// Runs the commands of -c and saves what they changed.
int runCommands(command::Session &session,
                const std::vector<std::string> &commands) {
  int status = 0;

  for (const std::string &line : commands) {
    const command::Status result = session.run(line);

    if (result == command::ABORT)
      return 1;

    if (result == command::FAILED)
      status = 1;
  }

  if (session.isModified() && !session.save())
    status = 1;

  return status;
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::istream &in,
        std::ostream &out, std::ostream &err) {
  static_cast<void>(in);
  Options options;
  const bool complete = parseOptions(args, options);

  if (options.version) {
    out << util::formatBuildInfo("PlistBuddy");
    return 0;
  }

  if (options.help) {
    command::Session("", false, out, err).run("Help");
    return 1;
  }

  if (!complete || options.files.empty()) {
    out << Usage;
    return 1;
  }

  command::Session session(options.files[0], options.xml, out, err);

  if (!session.load())
    return 1;

  if (options.files.size() > 1) {
    out << "Invalid Arguments\n\n";
    return 1;
  }

  return runCommands(session, options.commands);
}

} // namespace program
