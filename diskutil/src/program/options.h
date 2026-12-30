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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_DISKUTIL_PROGRAM_OPTIONS_H
#define OSXCROSS_DISKUTIL_PROGRAM_OPTIONS_H

// The command line as Apple's diskutil reads it: "--name value",
// "--name=value", "-n value", flags anywhere and "--" at the end of the
// options. The messages are those of Apple.

#include <map>
#include <string>
#include <vector>

namespace program {

struct Option {
  const char *name;      // "--format"
  const char *shortName; // "-f", or null
  const char *alias;     // another long name, or null
  const char *value;     // "<format>", or null for a flag
  const char *help;      // of an option with a value
};

struct Arguments {
  // By the name of the option; "" for a flag. The last one counts.
  std::map<std::string, std::string> values;
  // As the option was written, for messages.
  std::map<std::string, std::string> spelled;
  std::vector<std::string> positionals;

  bool has(const std::string &name) const { return values.count(name) != 0; }
  std::string get(const std::string &name) const {
    return has(name) ? values.at(name) : std::string();
  }
};

// Parses args from 'start'. With 'firstPositionalEnds' it stops behind the
// first positional, a command, and 'next' is the index behind it. Fails with
// a message for the usage.
bool parseArguments(const std::vector<std::string> &args, size_t start,
                    const std::vector<Option> &options, size_t maxPositionals,
                    bool firstPositionalEnds, Arguments &parsed, size_t &next,
                    std::string &message);

// "The value 'x' is invalid for '--name <value>'[: why]" and the help of the
// option.
std::string invalidValue(const Option &option, const Arguments &parsed,
                         const std::string &why);

} // namespace program

#endif // OSXCROSS_DISKUTIL_PROGRAM_OPTIONS_H
