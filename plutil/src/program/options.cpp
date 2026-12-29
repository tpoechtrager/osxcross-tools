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
 *  exception for OpenSSL; see plutil/COPYING.                         *
 ***********************************************************************/

#include "program/options.h"

#include "edit/edit.h"

namespace program {

namespace {

// The arguments after a command: 'count' of them, or the message 'error'.
bool take(const std::vector<std::string> &args, size_t &pos, size_t count,
          const char *message, std::vector<std::string> &values,
          std::string &error) {
  if (args.size() - pos < count) {
    error = message;
    return false;
  }

  values.assign(args.begin() + static_cast<std::ptrdiff_t>(pos),
                args.begin() + static_cast<std::ptrdiff_t>(pos + count));
  pos += count;
  return true;
}

bool parseInsert(const std::vector<std::string> &args, size_t &pos,
                 Options &options, std::string &error) {
  std::vector<std::string> values;

  if (!take(args, pos, 2,
            "'Insert' and 'Replace' require a key path, a type, and a value.",
            values, error))
    return false;

  options.keyPath = values[0];
  options.type = values[1];

  // Before the value and the files.
  if (!edit::isValueType(options.type)) {
    error = "Unknown insert or replace type " + options.type;
    return false;
  }

  // -array and -dictionary take no value.
  if (options.type == "-array" || options.type == "-dictionary")
    return true;

  // Apple's tool has another message here.
  if (!take(args, pos, 1,
            "'Insert' and 'Replace' require a key path, a type, and a value2.",
            values, error))
    return false;

  options.value = values[0];
  return true;
}

bool parseCommand(const std::vector<std::string> &args, size_t &pos,
                  Options &options, std::string &error) {
  const std::string &name = args[pos];
  std::vector<std::string> values;

  if (name == "-help") {
    options.command = HELP;
  } else if (name == "--version") {
    options.command = VERSION;
  } else if (name == "-lint") {
    options.command = LINT;
  } else if (name == "-p") {
    options.command = PRINT;
  } else if (name == "-convert" || name == "-create") {
    const bool convert = name == "-convert";
    options.command = convert ? CONVERT : CREATE;

    if (!take(args, ++pos, 1,
              convert ? "Missing format specifier for command."
                      : "'Create' requires a plist format.",
              values, error))
      return false;

    options.format = values[0];
    return true;
  } else if (name == "-insert" || name == "-replace") {
    options.command = name == "-insert" ? INSERT : REPLACE;
    return parseInsert(args, ++pos, options, error);
  } else if (name == "-remove" || name == "-type") {
    const bool remove = name == "-remove";
    options.command = remove ? REMOVE : TYPE;

    if (!take(args, ++pos, 1,
              remove ? "'Remove' requires a key path."
                     : "'Type' requires a key path.",
              values, error))
      return false;

    options.keyPath = values[0];
    return true;
  } else if (name == "-extract") {
    options.command = EXTRACT;

    if (!take(args, ++pos, 2,
              "'Extract' requires a key path and a plist format.", values,
              error))
      return false;

    options.keyPath = values[0];
    options.format = values[1];
    return true;
  } else {
    return true; // no command: -lint
  }

  ++pos;
  return true;
}

// An option that takes an argument.
bool takeArgument(const std::vector<std::string> &args, size_t &pos,
                  std::string &value, bool &given, std::string &error) {
  if (pos + 1 >= args.size()) {
    error = "Missing argument for " + args[pos] + ".";
    return false;
  }

  value = args[++pos];
  given = true;
  return true;
}

} // unnamed namespace

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error) {
  options = Options();
  size_t pos = 0;

  if (!args.empty() && !parseCommand(args, pos, options, error))
    return false;

  if (options.command == HELP || options.command == VERSION)
    return true;

  const bool insert =
      options.command == INSERT || options.command == REPLACE;
  bool rest = false; // after "--"

  for (; pos < args.size(); ++pos) {
    const std::string &arg = args[pos];

    if (rest || arg.empty() || arg == "-" || arg[0] != '-') {
      options.files.push_back(arg);
    } else if (arg == "--") {
      rest = true;
    } else if (arg == "-s") {
      options.silent = true;
    } else if (arg == "-r") {
      options.readable = true;
    } else if (arg == "-n") {
      options.noNewline = true;
    } else if (arg == "-append" && insert) {
      options.append = true;
    } else if (arg == "-header" && options.command == CONVERT) {
      options.header = true;
    } else if (arg == "-o") {
      if (!takeArgument(args, pos, options.output, options.hasOutput, error))
        return false;
    } else if (arg == "-e") {
      if (!takeArgument(args, pos, options.extension, options.hasExtension,
                        error))
        return false;
    } else if (arg == "-expect" && (options.command == EXTRACT ||
                                    options.command == TYPE)) {
      if (!takeArgument(args, pos, options.expect, options.hasExpect, error))
        return false;
    } else {
      error = "unrecognized option: " + arg;
      return false;
    }
  }

  if (options.files.empty()) {
    error = "No files specified.";
    return false;
  }

  if (options.command == PRINT && options.hasOutput) {
    error = "-o is not used with -p.";
    return false;
  }

  return true;
}

} // namespace program
