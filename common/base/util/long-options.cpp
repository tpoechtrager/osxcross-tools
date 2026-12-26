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

#include "common/base/util/long-options.h"

namespace util {

LongOptionReader::Kind LongOptionReader::read(std::string &name,
                                              std::string &value) {
  name.clear();
  value.clear();
  valueGiven = false;

  while (next < args.size()) {
    const std::string &arg = args[next++];

    if (!operandsOnly && arg == "--") {
      operandsOnly = true;
      continue;
    }

    if (operandsOnly || arg.size() < 2 || arg[0] != '-') {
      value = arg;
      return OPERAND;
    }

    if (arg[1] != '-') {
      value = "invalid option -- " + arg.substr(1, 1);
      return ERROR;
    }

    const size_t equals = arg.find('=');
    const std::string given =
        arg.substr(2, equals == std::string::npos ? equals : equals - 2);
    const LongOption *found = nullptr;
    size_t matches = 0;

    for (size_t i = 0; i < count; ++i) {
      const std::string full = options[i].name;

      if (full == given) {
        found = &options[i];
        matches = 1;
        break;
      }

      if (!given.empty() && full.compare(0, given.size(), given) == 0) {
        found = &options[i];
        ++matches;
      }
    }

    if (matches != 1) {
      value = matches == 0 ? "unrecognized option `--" + given + "'"
                           : "option `--" + given + "' is ambiguous";
      return ERROR;
    }

    name = found->name;

    if (equals != std::string::npos) {
      if (found->value == NO_VALUE) {
        value = "option `--" + name + "' doesn't allow an argument";
        return ERROR;
      }

      value = arg.substr(equals + 1);
      valueGiven = true;
    } else if (found->value == NEEDS_VALUE) {
      if (next >= args.size()) {
        value = "option `--" + name + "' requires an argument";
        return ERROR;
      }

      value = args[next++];
      valueGiven = true;
    }

    return OPTION;
  }

  return END;
}

bool LongOptionReader::takeOperand(std::string &value) {
  if (next >= args.size() || (!args[next].empty() && args[next][0] == '-'))
    return false;

  value = args[next++];
  return true;
}

} // namespace util
