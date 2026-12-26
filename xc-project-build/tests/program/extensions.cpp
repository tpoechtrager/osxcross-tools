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

// App extensions and XPC services, and their place in the app. The expected
// command lines and settings are those of Xcode 27.3 for these projects.

#include <string>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runIn(const std::string &project,
                    const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeSDKs();
  return harness::runProgram(args, harness::projectDir(project),
                             {"PATH=" + bin + ":/usr/bin:/bin"});
}

// The first line after the title of a step, "" if there is no such step.
std::string getCommand(const std::string &out, const std::string &title) {
  const size_t step = out.find("\n" + title);
  if (step == std::string::npos)
    return std::string();

  const size_t cd = out.find('\n', step + 1);
  const size_t command = out.find('\n', cd + 1) + 1;
  return out.substr(command, out.find('\n', command) - command);
}

} // unnamed namespace

TEST("-dry-run links app extensions and XPC services as Xcode") {
  const ut::RunResult result =
      runIn("extensions", {"-dry-run", "-alltargets", "ARCHS=arm64"});
  CHECK_EQ(result.exitCode, 0);
  const std::string build =
      harness::projectDir("extensions") + "/build/Release";

  for (const char *wrapper : {"Share.appex/Contents/MacOS/Share",
                              "Query.appex/Contents/MacOS/Query"}) {
    const std::string link =
        getCommand(result.out, "Ld " + build + "/" + wrapper);
    CHECK_CONTAINS(link, " -e _NSExtensionMain ");
    CHECK_CONTAINS(link, " -fapplication-extension ");
  }

  const std::string link = getCommand(
      result.out, "Ld " + build + "/Worker.xpc/Contents/MacOS/Worker");
  CHECK_NOT_CONTAINS(link, "-fapplication-extension");
  CHECK_NOT_CONTAINS(link, " -e ");

  // The host lists what it embeds, sorted by folder.
  const std::string plist =
      getCommand(result.out, "ProcessInfoPlistFile " + build +
                                 "/Host.app/Contents/Info.plist");
  CHECK_CONTAINS(plist, " -scanforprivacyfile " + build +
                            "/Host.app/Contents/Extensions/Query.appex "
                            "-scanforprivacyfile " +
                            build +
                            "/Host.app/Contents/PlugIns/Share.appex "
                            "-scanforprivacyfile " +
                            build +
                            "/Host.app/Contents/XPCServices/Worker.xpc ");
}

TEST("-dry-run embeds extensions in an iOS app") {
  const ut::RunResult result =
      runIn("ios-extensions", {"-dry-run", "-alltargets", "-sdk", "iphoneos",
                               "CODE_SIGNING_ALLOWED=NO"});
  CHECK_EQ(result.exitCode, 0);
  const std::string app = harness::projectDir("ios-extensions") +
                          "/build/Release-iphoneos/Host.app";
  const std::string plist =
      getCommand(result.out, "ProcessInfoPlistFile " + app + "/Info.plist");
  CHECK_CONTAINS(plist,
                 " -scanforprivacyfile " + app + "/PlugIns/Share.appex ");
  CHECK_CONTAINS(plist, "/PlugIns/Share.appex -requiredArchitecture arm64 ");
}

TEST("-showBuildSettings of extensions and services") {
  const ut::RunResult result =
      runIn("extensions", {"-showBuildSettings", "-alltargets"});
  CHECK_EQ(result.exitCode, 0);

  for (const char *line :
       {"    PACKAGE_TYPE = com.apple.package-type.app-extension\n",
        "    PACKAGE_TYPE = com.apple.package-type.extensionkit-extension\n",
        "    PACKAGE_TYPE = com.apple.package-type.xpc-service\n",
        "    PRODUCT_BUNDLE_PACKAGE_TYPE = XPC!\n",
        "    APPLICATION_EXTENSION_API_ONLY = YES\n",
        "    LD_ENTRY_POINT = _NSExtensionMain\n",
        "    WRAPPER_NAME = Worker.xpc\n",
        "    BUNDLE_EXECUTABLE_FOLDER_PATH = Contents/MacOS\n",
        "    BUNDLE_FORMAT = deep\n"})
    CHECK_CONTAINS(result.out, line);
}
