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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_BASE_UTIL_LONG_OPTIONS_H
#define OSXCROSS_COMMON_BASE_UTIL_LONG_OPTIONS_H

// Reads a command line of long options the way getopt_long() does, as the
// tools of Apple's installer packages take it: "--name value" or
// "--name=value", unique abbreviations, operands in between and "--". There
// are no short options. The messages are those of getopt_long().

#include <cstddef>
#include <string>
#include <vector>

namespace util {

enum OptionValue {
  NO_VALUE,
  NEEDS_VALUE,   // "--name=value", or the next argument
  OPTIONAL_VALUE // "--name" or "--name=value"
};

struct LongOption {
  const char *name; // without "--"
  OptionValue value;
};

class LongOptionReader {
public:
  enum Kind { OPTION, OPERAND, END, ERROR };

  // 'args' and 'options' must outlive the reader.
  template <size_t length>
  LongOptionReader(const std::vector<std::string> &args,
                   const LongOption (&options)[length])
      : args(args), options(options), count(length), next(0),
        operandsOnly(false), valueGiven(false) {}

  // The next argument: an option with its name in 'name' and its value, or an
  // operand in 'value'. ERROR leaves the message in 'value'.
  Kind read(std::string &name, std::string &value);

  // Whether the last option had a value, which may be empty.
  bool hasValue() const { return valueGiven; }

  // Takes the next argument as a further value, if there is one that does not
  // start with "-".
  bool takeOperand(std::string &value);

private:
  const std::vector<std::string> &args;
  const LongOption *options;
  size_t count;
  size_t next;
  bool operandsOnly;
  bool valueGiven;
};

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_LONG_OPTIONS_H
