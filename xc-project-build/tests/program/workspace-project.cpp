/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/



// The workspace project: a workspace with two projects, -list of the
// workspace and the build settings of its schemes. The expected values are
// those that Apple's xcodebuild 26.6 printed for it.

#include <string>

#include "harness/program.h"
#include "harness/settings.h"
#include "test-framework/test.h"

TEST("workspace: -scheme of a workspace") {
  const std::string dir = harness::projectDir("workspace");
  const harness::SettingsResult result = harness::showBuildSettings(
      "workspace", {"-workspace", "ws.xcworkspace", "-scheme", "App"});
  REQUIRE(result.run.exitCode == 0);
  CHECK_EQ(result.get("App", "CONFIGURATION"), "Debug");
  CHECK_EQ(result.get("App", "PROJECT_DIR"), dir + "/App");
  CHECK_EQ(result.get("App", "SRCROOT"), dir + "/App");
  // The directory of the workspace, not the project (a project on its own
  // has the path of the .xcodeproj here).
  CHECK_EQ(result.get("App", "WORKSPACE_DIR"), dir);
  CHECK_EQ(result.get("App", "PRODUCT_NAME"), "App");
}

TEST("workspace: HEADER_SEARCH_PATHS adds the include of the products") {
  // The project of App sets $(BUILT_PRODUCTS_DIR)/include itself and gets
  // the include directory a second time in front of it.
  const harness::SettingsResult result = harness::showBuildSettings(
      "workspace", {"-workspace", "ws.xcworkspace", "-scheme", "App"});
  const std::string products = result.get("App", "BUILT_PRODUCTS_DIR");
  CHECK_CONTAINS(products, "/Library/Developer/Xcode/DerivedData/ws-");
  CHECK_EQ(result.get("App", "HEADER_SEARCH_PATHS"),
           products + "/include " + products + "/include");

  const harness::SettingsResult lib = harness::showBuildSettings(
      "workspace", {"-workspace", "ws.xcworkspace", "-scheme", "Lib"});
  CHECK_EQ(lib.get("Lib", "HEADER_SEARCH_PATHS"),
           lib.get("Lib", "BUILT_PRODUCTS_DIR") + "/include ");
  CHECK_EQ(lib.get("Lib", "WORKSPACE_DIR"),
           harness::projectDir("workspace"));
}

TEST("workspace: -list of a workspace") {
  ut::RunResult result = harness::runXcodebuild(
      {"-workspace", "ws.xcworkspace", "-list"},
      harness::projectDir("workspace"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out,
           "Command line invocation:\n    " + harness::xcodebuildPath() +
               " -workspace ws.xcworkspace -list\n\n"
               "Information about workspace \"ws\":\n"
               "    Schemes:\n"
               "        App\n"
               "        Lib\n"
               "\n");

  result = harness::runXcodebuild({"-workspace", "ws.xcworkspace", "-list",
                                   "-json"},
                                  harness::projectDir("workspace"));
  CHECK_EQ(result.out, "{\n"
                       "  \"workspace\" : {\n"
                       "    \"name\" : \"ws\",\n"
                       "    \"schemes\" : [\n"
                       "      \"App\",\n"
                       "      \"Lib\"\n"
                       "    ]\n"
                       "  }\n"
                       "}\n");
}
