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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

// The commands that are not ours and the usage.

#include "harness/run.h"
#include "test-framework/test.h"

TEST("other commands are refused") {
  const harness::Result result = harness::runTool({"list"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "Error: 'list' is not supported; only 'image' is\n");

  for (const char *command : {"attach", "resize", "chpass"}) {
    const harness::Result image =
        harness::runTool({"image", command, "--nobrowse", "x"});
    CHECK_EQ(image.status, 1);
    CHECK_EQ(image.err, std::string("Error: 'image ") + command +
                            "' is not supported\n");
  }

  CHECK_EQ(harness::runTool({"image", "bogus"}).status, 64);
  CHECK_EQ(harness::runTool({}).status, 1);
  CHECK_EQ(harness::runTool({"--help"}).status, 0);
  CHECK_EQ(harness::runTool({"image"}).status, 0);
  CHECK_EQ(harness::runTool({"image", "create", "from"}).status, 0);
  CHECK_CONTAINS(harness::runTool({"--version"}).out, "diskutil");
}
