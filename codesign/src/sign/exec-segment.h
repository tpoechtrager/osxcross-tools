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

#ifndef OSXCROSS_CODESIGN_SIGN_EXEC_SEGMENT_H
#define OSXCROSS_CODESIGN_SIGN_EXEC_SEGMENT_H

// The executable segment flags that a signature records for entitlements.
// Which entitlement sets which flag is what Apple's codesign does when it
// signs; the format only has the flags (signature::ExecSeg*).

#include <cstdint>
#include <string>

namespace sign {

// The flags of the executable segment (signature::ExecSeg*) that
// entitlements ask for, as Apple's codesign sets them: get-task-allow and
// run-unsigned-code allow unsigned pages, and the private entitlements of
// debuggers, JIT, library validation and blessed CDHashes have flags of
// their own. Only the boolean value true counts. 'plist' is the XML or
// binary property list; 0 if it cannot be read.
uint64_t getExecSegFlags(const std::string &plist);

} // namespace sign

#endif // OSXCROSS_CODESIGN_SIGN_EXEC_SEGMENT_H
