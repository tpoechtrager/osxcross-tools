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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_DITTO_PROGRAM_CONSOLE_H
#define OSXCROSS_DITTO_PROGRAM_CONSOLE_H

// The messages of ditto, all on standard error.

#include <ostream>
#include <set>
#include <string>

namespace program {

class Console {
public:
  Console(std::ostream &err, int verbosity)
      : verbosity(verbosity), failed(false), err(err) {}

  // "ditto: <message>"; the run fails.
  void error(const std::string &message);
  // "ditto: <path>: <reason>"; the run fails.
  void error(const std::string &path, const std::string &reason);
  // The same with the text of an errno value.
  void systemError(const std::string &path, int errorNumber);
  // "ditto: <message>" without failing.
  void warning(const std::string &message);
  // The same, but only once for each 'key'.
  void warnOnce(const std::string &key, const std::string &message);
  // A line of -V (with 'level' 2) or -v (1), without a prefix.
  void progress(int level, const std::string &line);

  int verbosity;
  bool failed;

private:
  std::ostream &err;
  std::set<std::string> warned;
};

// A path as the messages show it: relative ones start with "./".
std::string showPath(const std::string &path);

} // namespace program

#endif // OSXCROSS_DITTO_PROGRAM_CONSOLE_H
