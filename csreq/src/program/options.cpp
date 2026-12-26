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
 *  exception for OpenSSL; see csreq/COPYING.                          *
 ***********************************************************************/

#include "program/options.h"

namespace program {

namespace {

struct Option {
  const char *name;
  char letter;
  bool takesValue;
};

// csreq(1) names the short options only. The long ones --requirements and
// --text are those that Apple's csreq of macOS 27 takes.
const Option Known[] = {{"binary", 'b', true},
                        {"requirements", 'r', true},
                        {"text", 't', false},
                        {"verbose", 'v', false}};

void apply(char letter, const std::string &value, Options &options) {
  switch (letter) {
  case 'b':
    options.binary = value;
    options.hasBinary = true;
    break;
  case 'r':
    options.requirement = value;
    options.hasRequirement = true;
    break;
  case 't':
    options.text = true;
    break;
  default:
    ++options.verbose;
    break;
  }
}

const Option *findShort(char letter) {
  for (const Option &option : Known) {
    if (option.letter == letter)
      return &option;
  }

  return nullptr;
}

} // unnamed namespace

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error) {
  error.clear();

  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];

    if (arg == "--")
      break;

    if (arg.size() < 2 || arg[0] != '-')
      continue;

    if (arg[1] != '-') {
      for (size_t j = 1; j < arg.size(); ++j) {
        const Option *option = findShort(arg[j]);

        if (!option) {
          error = std::string("invalid option -- ") + arg[j];
          return false;
        }

        if (!option->takesValue) {
          apply(option->letter, "", options);
          continue;
        }

        std::string value = arg.substr(j + 1);

        if (value.empty()) {
          if (i + 1 >= args.size()) {
            error = std::string("option requires an argument -- ") + arg[j];
            return false;
          }

          value = args[++i];
        }

        apply(option->letter, value, options);
        break;
      }

      continue;
    }

    const size_t equals = arg.find('=');
    const std::string name =
        arg.substr(2, equals == std::string::npos ? equals : equals - 2);

    // An option of this tool, only in full.
    if (name == "version" && equals == std::string::npos) {
      options.version = true;
      return true;
    }

    const Option *found = nullptr;
    size_t matches = 0;

    for (const Option &option : Known) {
      const std::string full = option.name;

      if (!full.compare(0, name.size(), name)) {
        found = &option;
        ++matches;
      }
    }

    if (matches != 1 || name.empty()) {
      error = "unrecognized option `" + arg + "'";
      return false;
    }

    std::string value;

    if (equals != std::string::npos) {
      if (!found->takesValue) {
        error = std::string("option `--") + found->name +
                "' doesn't allow an argument";
        return false;
      }

      value = arg.substr(equals + 1);
    } else if (found->takesValue) {
      if (i + 1 >= args.size()) {
        error = std::string("option `--") + found->name +
                "' requires an argument";
        return false;
      }

      value = args[++i];
    }

    apply(found->letter, value, options);
  }

  return true;
}

} // namespace program
