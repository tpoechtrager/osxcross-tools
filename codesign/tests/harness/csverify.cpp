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

#include "harness/csverify.h"

#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

std::string SignatureCheck::get(const std::string &key) const {
  const auto entry = values.find(key);

  if (entry == values.end())
    FAIL("csverify.py printed no " + key + ":\n" + process.out +
         process.err);

  return entry->second;
}

SignatureCheck checkSignature(const std::string &path,
                              const std::vector<std::string> &args) {
  std::vector<std::string> command = {
      requirePython(), "-I", ut::sourceDir() + "/tests/scripts/csverify.py",
      path};
  command.insert(command.end(), args.begin(), args.end());

  SignatureCheck check;
  check.process = ut::runProcess(command, {"PATH=/usr/bin:/bin"},
                                 std::string(), std::string(),
                                 6 * ut::DefaultTimeoutSeconds);

  if (check.process.exitCode != 0 && check.process.exitCode != 1)
    FAIL("csverify.py failed:\n" + check.process.err);

  for (const std::string &line : ut::splitLines(check.process.out)) {
    const size_t equals = line.find('=');

    if (equals == std::string::npos)
      continue;

    const std::string key = line.substr(0, equals);

    if (key.size() > 6 && !key.compare(key.size() - 6, 6, ".error"))
      check.errors += line + "\n";
    else
      check.values[key] = line.substr(equals + 1);
  }

  return check;
}

} // namespace harness
