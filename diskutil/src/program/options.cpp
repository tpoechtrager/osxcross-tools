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

#include "program/options.h"

namespace program {

namespace {

std::string helpLine(const Option &option, const std::string &spelled) {
  return "Help:  " + spelled + " " + option.value + "  " + option.help;
}

const Option *findOption(const std::vector<Option> &options,
                         const std::string &name) {
  for (const Option &option : options) {
    if (name == option.name ||
        (option.shortName && name == option.shortName) ||
        (option.alias && name == option.alias))
      return &option;
  }

  return nullptr;
}

} // unnamed namespace

bool parseArguments(const std::vector<std::string> &args, size_t start,
                    const std::vector<Option> &options, size_t maxPositionals,
                    bool firstPositionalEnds, Arguments &parsed, size_t &next,
                    std::string &message) {
  bool optionsEnded = false;

  for (next = start; next < args.size();) {
    const std::string &arg = args[next++];

    if (!optionsEnded && arg == "--") {
      optionsEnded = true;
      continue;
    }

    if (optionsEnded || arg.size() < 2 || arg[0] != '-') {
      if (parsed.positionals.size() == maxPositionals) {
        message = "Unexpected argument '" + arg + "'";
        return false;
      }

      parsed.positionals.push_back(arg);

      if (firstPositionalEnds)
        return true;

      continue;
    }

    const size_t equals =
        arg.compare(0, 2, "--") == 0 ? arg.find('=') : std::string::npos;
    const std::string name = arg.substr(0, equals);
    const Option *option = findOption(options, name);

    if (!option || (!option->value && equals != std::string::npos)) {
      message = "Unknown option '" + arg + "'";
      return false;
    }

    std::string value;

    if (option->value) {
      if (equals != std::string::npos) {
        value = arg.substr(equals + 1);
      } else if (next < args.size() &&
                 (args[next].size() < 2 || args[next][0] != '-')) {
        value = args[next++];
      } else {
        message = "Missing value for '" + name + " " + option->value + "'\n" +
                  helpLine(*option, name);
        return false;
      }
    }

    parsed.values[option->name] = value;
    parsed.spelled[option->name] = name;
  }

  return true;
}

std::string invalidValue(const Option &option, const Arguments &parsed,
                         const std::string &why) {
  const std::string &spelled = parsed.spelled.at(option.name);
  return "The value '" + parsed.values.at(option.name) + "' is invalid for '" +
         spelled + " " + option.value + "'" +
         (why.empty() ? "" : ": " + why) + "\n" + helpLine(option, spelled);
}

} // namespace program
