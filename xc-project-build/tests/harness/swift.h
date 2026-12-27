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
// OSXCross wrapper if $FAKE_NO_SWIFT is set. All calls go into the tool log
// as "swiftc <arguments> (SDK <sdk>)".
//
// Every other call writes the module, the header (with the lines of the
// sources that have @objc) and the objects and dependency files of the
// -output-file-map. As with the real one, -incremental keeps the objects if
// there is a build record and no source is newer, and interfaces that stay the
// same are not written again. Variables of the environment change what it does:
//
//   FAKE_FAIL=<name>       fails if a source has that file name, and leaves
//                          the text "broken" in the objects
//   FAKE_SWIFT_SKIP=<end>  does not write the files whose names end so
//   FAKE_SWIFT_SLEEP=<seconds>  waits and writes "swiftc end" to the log
//                          before it writes the header
//   FAKE_SWIFT_HEADER=<path>  one more file for the dependency files
void makeFakeSwiftc(const std::string &bin, const std::string &log);

} // namespace harness

#endif // OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SWIFT_H
