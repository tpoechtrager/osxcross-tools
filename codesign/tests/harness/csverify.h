/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_TESTS_HARNESS_CSVERIFY_H
#define OSXCROSS_CODESIGN_TESTS_HARNESS_CSVERIFY_H

// tests/scripts/csverify.py, the independent checker of signatures.

#include <map>
#include <string>
#include <vector>

#include "test-framework/process.h"

namespace harness {

struct SignatureCheck {
  ut::RunResult process;
  std::map<std::string, std::string> values; // "0.cd0.identifier" -> ...
  std::string errors;                        // the "error" lines

  bool isValid() const { return process.exitCode == 0 && errors.empty(); }

  // The value of a key; ends the test if there is none.
  std::string get(const std::string &key) const;
  bool has(const std::string &key) const { return values.count(key) != 0; }
};

// Checks the signatures of a Mach-O file. 'args' are added to the command
// line, such as {"--info", path}.
SignatureCheck checkSignature(const std::string &path,
                              const std::vector<std::string> &args =
                                  std::vector<std::string>());

} // namespace harness

#endif // OSXCROSS_CODESIGN_TESTS_HARNESS_CSVERIFY_H
