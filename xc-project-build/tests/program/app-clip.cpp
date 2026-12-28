/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

// An iOS app with an App Clip (tests/projects/app-clip). The options of the
// link and of actool are those of Xcode 27.3 for such a project.

#include <pwd.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runIn(const std::string &dir, std::vector<std::string> args,
                    const std::string &actool) {
  const std::string bin = harness::makeFakeToolchain();
  // An archive gives the products to the user.
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  return harness::runProgram(args, dir,
                             {"PATH=" + bin + ":/usr/bin:/bin",
                              std::string("USER=") + user->pw_name,
                              "ACTOOL=" + actool});
}

// An actool that appends its arguments to a file.
std::string writeActool() {
  const std::string path = ut::tmpDir() + "/actool";
  REQUIRE(ut::writeFile(
      path,
      "#!/bin/sh\n"
      "echo \"$*\" >> \"$0.log\"\n"
      "case $* in *--version*) echo 'short-bundle-version 99'; exit 0 ;; esac\n"
      "while [ $# -gt 0 ]; do\n"
      "  case $1 in\n"
      "  --compile) mkdir -p \"$2\" && echo car > \"$2/Assets.car\" ;;\n"
      "  --output-partial-info-plist) echo '<plist version=\"1.0\"><dict/>"
      "</plist>' > \"$2\" ;;\n"
      "  esac\n"
      "  shift\n"
      "done\n",
      0755));
  return path;
}

} // unnamed namespace

TEST("an archive of an app with an App Clip") {
  const std::string dir = harness::copyProject("app-clip");
  const std::string actool = writeActool();
  const std::string archive = ut::tmpDir() + "/A.xcarchive";
  const ut::RunResult result =
      runIn(dir,
            {"-scheme", "Host", "-destination", "generic/platform=iOS",
             "-derivedDataPath", ut::tmpDir() + "/dd", "-archivePath", archive,
             "CODE_SIGNING_ALLOWED=NO",
             "ASSETCATALOG_COMPILER_GENERATE_ASSET_SYMBOLS=NO", "archive"},
            actool);
  CHECK_EQ(result.exitCode, 0);

  const std::string app = archive + "/Products/Applications/Host.app";
  CHECK(ut::pathExists(app + "/Host"));
  CHECK(ut::pathExists(app + "/AppClips/Clip.app/Clip"));
  CHECK(ut::pathExists(app + "/AppClips/Clip.app/Info.plist"));
  CHECK(ut::pathExists(app + "/AppClips/Clip.app/Assets.car"));
  // The clip is not installed by itself.
  CHECK(!ut::pathExists(archive + "/Products/Applications/Clip.app"));

  CHECK_CONTAINS(harness::readToolLog("clang"), " -framework AppClip ");

  std::string log;
  REQUIRE(ut::readFile(actool + ".log", log));
  CHECK_CONTAINS(log, " --standalone-icon-behavior none ");
}
