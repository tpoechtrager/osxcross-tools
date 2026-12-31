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

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_COLOR_H
#define OSXCROSS_MACHO_RUN_SUPPORT_COLOR_H

// Colors for the messages of the loader on stderr. Not for what the program
// writes.

#include <string>

namespace color {

// True if a message written now gets colors: stderr is a terminal, NO_COLOR is
// unset or empty and TERM is set and not "dumb". The program shares fd 2 with
// the loader and may redirect it at any time, so ask for every message. Safe in
// a signal handler.
bool enabled();

// The styles of one message, by meaning. Without color they return the text
// unchanged.
// Made for one message and used by one thread.
class Style {
public:
  Style() : on(enabled()) {}
  explicit Style(bool colored) : on(colored) {}

  std::string error(const std::string &s) const { return wrap("1;31", s); }
  std::string warning(const std::string &s) const { return wrap("1;33", s); }
  std::string note(const std::string &s) const { return wrap("1;36", s); }
  std::string strong(const std::string &s) const { return wrap("1", s); }
  std::string option(const std::string &s) const { return wrap("36", s); }

  // The text of an error or reason, with styles for the options, signals,
  // instructions and CPU features that it names.
  std::string markup(const std::string &s) const;

private:
  std::string wrap(const char *code, const std::string &s) const;

  bool on;
};

} // namespace color

#endif // OSXCROSS_MACHO_RUN_SUPPORT_COLOR_H
