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

#include "harness/linker.h"

#include <cstdlib>

#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace harness {

std::string linkMachO(const std::string &output,
                      const std::vector<std::string> &args,
                      const std::string &source) {
  const char *bin = getenv("CODESIGN_TEST_CLANG");

  if (!bin || !*bin)
    SKIP("CODESIGN_TEST_CLANG is not set");

  const std::string clang = std::string(bin) + "/clang";

  if (!ut::pathExists(clang) || !ut::pathExists(std::string(bin) +
                                                "/ld64.lld"))
    SKIP(std::string("no clang and ld64.lld in ") + bin);

  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/" + output + ".c", source));
  std::vector<std::string> command = {clang, "-nostdlib", "-fuse-ld=lld",
                                      "-Wl,-e,_main"};
  command.insert(command.end(), args.begin(), args.end());
  command.push_back("-o");
  command.push_back(dir + "/" + output);
  command.push_back(dir + "/" + output + ".c");

  // Clang 14 and later leave empty directories in TMPDIR when they compile
  // for several architectures.
  const ut::RunResult result = ut::runProcess(
      command, {"PATH=" + std::string(bin) + ":/usr/bin:/bin", "TMPDIR=" + dir},
      std::string(), dir, 12 * ut::DefaultTimeoutSeconds);

  if (result.exitCode != 0)
    FAIL("clang failed:\n" + result.err);

  return dir + "/" + output;
}

} // namespace harness
