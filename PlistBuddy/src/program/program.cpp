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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

#include "program/program.h"

#include <istream>
#include <ostream>

#include "command/execute.h"
#include "common/base/util/build-info.h"
#include "program/options.h"

namespace program {

namespace {

const char *const Usage =
    "Usage: PlistBuddy [-cxlh] <file.plist>\n"
    "    -c \"<command>\"  run the command; several run in their order.\n"
    "                    Without -c, commands are read from the input\n"
    "    -x              print XML property lists\n"
    "    -l              fail if the path of the file has a symbolic link\n"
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

// Runs the commands of the input. Nothing is saved without Save. A command that
// is not understood does not change the exit status, unlike a failed one.
int runInteractive(command::Session &session, std::istream &in,
                   std::ostream &out) {
  int status = 0;
  std::string line;

  for (;;) {
    out << "Command: " << std::flush;

    // A last line without a newline is not run.
    if (!std::getline(in, line) || in.eof())
      break;

    if (line.empty())
      continue;

    const command::Status result = session.run(line);

    if (result == command::QUIT)
      break;

    if (result == command::FAILED)
      status = 1;
  }

  return status;
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::istream &in,
        std::ostream &out, std::ostream &err) {
  Options options;
  const bool complete = parseOptions(args, options);

  if (options.version) {
    out << util::formatBuildInfo("PlistBuddy");
    return 0;
  }

  if (options.help) {
    command::Session("", false, false, out, err).run("Help");
    return 1;
  }

  if (!complete || options.files.empty()) {
    out << Usage;
    return 1;
  }

  command::Session session(options.files[0], options.xml, options.noLinks, out,
                           err);

  if (!session.load())
    return 1;

  if (options.files.size() > 1) {
    out << "Invalid Arguments\n\n";
    return 1;
  }

  if (options.commands.empty())
    return runInteractive(session, in, out);

  return runCommands(session, options.commands);
}

} // namespace program
