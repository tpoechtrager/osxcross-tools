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

#include "extract/router.h"

#include "test-framework/test.h"

TEST("a hard-linked file that would be held in memory has a limit") {
  extract::Index index;
  extract::SdkDirectory directory;
  directory.app = "Xcode.app";
  directory.platform = "MacOSX";
  directory.name = "MacOSX.sdk";
  index.directories.push_back(directory);
  // A second path of the file of the header at offset 0 in the same SDK.
  index.linkTargets[0].push_back({0, "b"});

  extract::OutputPlan plan;
  plan.platform = "MacOSX";
  plan.name = "MacOSX.sdk";
  std::vector<std::unique_ptr<extract::Target> > targets;
  targets.emplace_back(new extract::Target);
  targets[0]->plan = &plan;
  const extract::ExtractOptions options;
  extract::Router router(targets, index, "Xcode.app", options);

  archive::CpioEntry e;
  e.name = "Xcode.app/Contents/Developer/Platforms/MacOSX.platform/"
           "Developer/SDKs/MacOSX.sdk/a";
  e.mode = 0100644;
  e.nlink = 2;
  e.size = extract::MaxHeldFileSize + 1;
  CHECK(router.entry(e) == archive::CpioHandler::STOP);
  CHECK_EQ(router.message(),
           "the hard-linked file " + e.name + " is larger than expected");
}
