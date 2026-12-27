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

#include "common/tests/harness/profiles.h"

#include "common/tests/harness/openssl.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace harness {

std::string makeProfile(const std::string &pki, const std::string &name,
                        const std::vector<std::string> &options,
                        const std::string &signer) {
  const std::string path = ut::tmpDir() + "/" + name;
  std::vector<std::string> command = {
      requirePython(), "-I",
      std::string(UT_COMMON_DIR) + "/tests/scripts/mkprofile.py", "--out", path,
      "--signer", pki + "/" + signer + "-identity.pem", "--team", "TEAM123456",
      "--openssl", requireOpenSSL()};
  command.insert(command.end(), options.begin(), options.end());
  const ut::RunResult result =
      ut::runProcess(command, {"PATH=/usr/bin:/bin"});

  if (result.exitCode != 0)
    FAIL("mkprofile.py failed:\n" + result.err);

  return path;
}

} // namespace harness
