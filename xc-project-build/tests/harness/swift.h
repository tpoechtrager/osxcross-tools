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


#ifndef OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SWIFT_H
#define OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SWIFT_H

// A fake swiftc for the fake toolchain of harness/toolchain.h.

#include <string>

namespace harness {

// Writes the program bin/swiftc, which the fake xcrun runs with the SDK of
// its --sdk. It answers --version with "Swift version $FAKE_SWIFT_VERSION"
// (default 6.4) and -print-target-info, and fails with the message of the
// OSXCross wrapper if $FAKE_NO_SWIFT is set. Every other call writes the
// outputs that -emit-module-path, -emit-objc-header-path and the
// -output-file-map name; dependency files list the inputs. All calls go into
// the tool log as "swiftc <arguments> (SDK <sdk>)".
void makeFakeSwiftc(const std::string &bin, const std::string &log);

} // namespace harness

#endif // OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SWIFT_H
