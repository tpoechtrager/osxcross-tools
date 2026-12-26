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

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_SESSION_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_SESSION_H

#include <ostream>
#include <string>

#include "program/options.h"
#include "service/client.h"
#include "service/clock.h"
#include "service/log.h"

namespace program {

// What the commands that contact Apple work with.
struct Session {
  const Options &options;
  service::Client &client;
  service::Clock &clock;
  service::Log &log;
  std::ostream &out;
  std::ostream &err;
  bool isTerminal; // 'out'

  // Whether to report steps before the result.
  bool showsProgress() const {
    return options.progress && options.format == NORMAL;
  }

  // Prints an error and returns the exit status for it.
  int fail(const std::string &text) const {
    err << "notarytool: " << text << "\n";
    return 1;
  }
};

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_SESSION_H
