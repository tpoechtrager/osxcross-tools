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

// The test program of the precompiled header (see build-pch.sh). It exits
// with 0 if the standard library works.

#include "common/pch/probe.h"

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

bool isExpected(const std::string &text) { return text == "a1b2c3"; }

int main() {
  std::map<std::string, int> values;
  values["c"] = 3;
  values["a"] = 1;
  values["b"] = 2;

  std::vector<std::string> parts;
  for (const auto &value : values)
    parts.push_back(value.first + std::to_string(value.second));

  std::unique_ptr<std::string> text(new std::string);
  std::function<void(const std::string &)> append =
      [&text](const std::string &part) { *text += part; };
  std::for_each(parts.begin(), parts.end(), append);
  return isExpected(*text) ? 0 : 1;
}
