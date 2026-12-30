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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "target/target.h"
#include "test-framework/test.h"

TEST("the systems to compile for, around each border") {
  const struct {
    target::Platform platform;
    const char *deployment;
    const char *runtimes;
  } rows[] = {
      {target::MACOS, "10.13", "10.13 10.14 11.0"},
      {target::MACOS, "10.13.6", "10.13.6 10.14 11.0"},
      {target::MACOS, "10.14", "10.14 11.0"},
      {target::MACOS, "10.14.1", "10.14.1 11.0"},
      {target::MACOS, "10.15", "10.15 11.0"},
      {target::MACOS, "11.0", "11.0"},
      {target::MACOS, "11.1", "11.1"},
      {target::IOS, "12.0", "12.0 12.3 13.0 14.0"},
      {target::IOS, "12.2", "12.2 12.3 13.0 14.0"},
      {target::IOS, "12.3", "12.3 13.0 14.0"},
      {target::IOS, "12.4", "12.4 13.0 14.0"},
      {target::IOS, "12.5", "12.5 13.0 14.0"},
      {target::IOS, "13.0", "13.0 14.0"},
      {target::IOS, "13.1", "13.1 14.0"},
      {target::IOS, "14.0", "14.0"},
      {target::IOS, "14.1", "14.1"},
  };
  for (const auto &row : rows) {
    ut::Context context(row.deployment);
    target::Target target;
    target.platform = row.platform;
    REQUIRE(target::parseVersion(row.deployment, target.deployment));
    std::string runtimes;
    for (const target::Version &runtime : target::getRuntimes(target)) {
      runtimes += (runtimes.empty() ? "" : " ") +
                  std::to_string(runtime.major) + "." +
                  std::to_string(runtime.minor);
      if (runtime.patch)
        runtimes += "." + std::to_string(runtime.patch);
    }
    CHECK_EQ(runtimes, row.runtimes);
  }
}
