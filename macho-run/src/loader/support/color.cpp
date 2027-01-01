/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#include "color.h"
#include <cstdlib>
#include <cstring>
#include <regex>
#include <termios.h>
#include <unistd.h>

namespace color {

// Whether the environment allows colors (NO_COLOR, TERM), whatever stderr is.
static bool wanted() {
  const char *noColor = getenv("NO_COLOR");
  const char *term = getenv("TERM");
  return !(noColor && *noColor) && term && *term && strcmp(term, "dumb") != 0;
}

// Read at the start: getenv() is not safe in a signal handler.
static const bool Wanted = wanted();

bool enabled() {
  // Not isatty(), which is not on the list of functions that are safe in a
  // signal handler.
  termios t;
  return Wanted && tcgetattr(STDERR_FILENO, &t) == 0;
}

std::string Style::wrap(const char *code, const std::string &s) const {
  return on ? std::string("\033[") + code + "m" + s + "\033[0m" : s;
}

std::string Style::markup(const std::string &s) const {
  if (!on)
    return s;

  // Options in color; signals, instruction bytes and CPU features in bold. The
  // first group is what precedes the name, the second the name.
  static const std::regex Options("(^|[ (])(--[a-z][a-z-]*|-pagezero_size)");
  static const std::regex Names(
      "(^|[ (])(SIG[A-Z]+|instruction (?:bytes(?: "
      "[0-9a-f]{2}){4}|0x[0-9a-f]+(?: 0x[0-9a-f]+)?))");
  static const std::regex Features("(needs |lacks |\\()([A-Z][A-Z0-9]+(?:(?:, "
                                   "| and )[A-Z][A-Z0-9]+)*)(?=[ ,)])");

  const std::string bold = "$1" + strong("$2");
  return std::regex_replace(
      std::regex_replace(std::regex_replace(s, Names, bold), Features, bold),
      Options, "$1" + option("$2"));
}

} // namespace color
