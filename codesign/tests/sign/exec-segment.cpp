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

#include "sign/exec-segment.h"

#include "test-framework/test.h"

TEST("the flags of the executable segment that entitlements ask for") {
  // Apple's codesign on macOS 26 wrote 0xd1 for this property list into
  // an executable: 0x1 for the executable, 0x10 for get-task-allow, 0x40
  // for dynamic-codesigning and 0x80 for skipping library validation. The
  // debugger entitlement is a string and run-unsigned-code is false.
  const std::string plist =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">"
      "<dict><key>get-task-allow</key><true/>"
      "<key>dynamic-codesigning</key><true/>"
      "<key>com.apple.private.skip-library-validation</key><true/>"
      "<key>run-unsigned-code</key><false/>"
      "<key>com.apple.private.cs.debugger</key><string>yes</string>"
      "</dict></plist>\n";
  CHECK_EQ(sign::getExecSegFlags(plist), 0xd0u);

  CHECK_EQ(sign::getExecSegFlags(
               "<plist><dict><key>run-unsigned-code</key><true/>"
               "<key>com.apple.private.cs.debugger</key><true/>"
               "<key>com.apple.private.amfi.can-load-cdhash</key><true/>"
               "<key>com.apple.private.amfi.can-execute-cdhash</key><true/>"
               "</dict></plist>"),
           0x330u);
  CHECK_EQ(sign::getExecSegFlags("<plist><dict/></plist>"), 0u);
  CHECK_EQ(sign::getExecSegFlags("not a plist"), 0u);
}
