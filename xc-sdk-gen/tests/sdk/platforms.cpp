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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "sdk/platforms.h"

#include "test-framework/test.h"

TEST("the platforms are those of gen_sdk_package.sh in its order") {
  const std::vector<sdk::PlatformName> &names = sdk::platformNames();
  const char *directories[] = {"MacOSX",           "iPhoneOS",
                               "iPhoneSimulator",  "AppleTVOS",
                               "AppleTVSimulator", "WatchOS",
                               "WatchSimulator",   "XROS",
                               "XRSimulator"};
  const char *options[] = {"macos",          "ios",
                           "ios-simulator",  "tvos",
                           "tvos-simulator", "watchos",
                           "watchos-simulator", "xros",
                           "xros-simulator"};
  REQUIRE(names.size() == 9);

  for (size_t i = 0; i < 9; i++) {
    CHECK_EQ(std::string(names[i].directory), directories[i]);
    CHECK_EQ(std::string(names[i].option), options[i]);
    CHECK_EQ(sdk::optionOf(directories[i]), options[i]);
  }

  CHECK_EQ(sdk::optionOf("DriverKit"), "");
  CHECK_CONTAINS(sdk::optionList(), "macos, ios, ios-simulator");
}

TEST("platformDirectories reads lists and all") {
  std::vector<std::string> directories;
  std::string unknown;
  REQUIRE(sdk::platformDirectories({"macos"}, directories, unknown));
  CHECK_EQ(directories.size(), 1u);
  CHECK_EQ(directories[0], "MacOSX");

  // The order is that of the list, each once.
  REQUIRE(sdk::platformDirectories({"tvos", "macos", "tvos"}, directories,
                                   unknown));
  CHECK_EQ(directories.size(), 2u);
  CHECK_EQ(directories[0], "AppleTVOS");
  CHECK_EQ(directories[1], "MacOSX");

  REQUIRE(sdk::platformDirectories({"all"}, directories, unknown));
  CHECK_EQ(directories.size(), 9u);
  CHECK_EQ(directories[0], "MacOSX");
  CHECK_EQ(directories[8], "XRSimulator");

  REQUIRE(sdk::platformDirectories({"xros", "all"}, directories, unknown));
  CHECK_EQ(directories.size(), 9u);
  CHECK_EQ(directories[0], "XROS");

  CHECK(!sdk::platformDirectories({"macos", "linux"}, directories, unknown));
  CHECK_EQ(unknown, "linux");
  // The names are exact.
  CHECK(!sdk::platformDirectories({"MacOSX"}, directories, unknown));
  CHECK(!sdk::platformDirectories({"macOS"}, directories, unknown));
}
