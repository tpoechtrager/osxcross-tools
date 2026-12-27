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


#ifndef OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_TOOLCHAIN_H
#define OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_TOOLCHAIN_H

// Fake compilers and tools for builds without OSXCross.

#include <string>

namespace harness {

// The fake SDKs of makeFakeSDKs() and, in the same bin directory, an xcrun
// that also runs clang, clang++, libtool, lipo, dsymutil and strip, and a
// codesign. The tools write their outputs (-o, -output, the .d file of
// -MF with the source and $FAKE_HEADER) and append each call as
// "<tool> <arguments>" to toolLog(). clang fails for an iOS target unless
// SDKROOT or --sdk names an iOS SDK. Variables of the environment change
// what they do:
//
//   FAKE_FAIL=<name>      clang fails for the source of that file name
//   FAKE_SLEEP=<seconds>  clang waits and writes "start" and "end" to
//                         toolLog() + ".parallel"
//   FAKE_RESOURCES=<dir>  what "clang -print-resource-dir" prints
//   FAKE_LD_REJECTS=<options>  linker options that "-Wl,-v" reports as unknown
//   FAKE_VERSION=<version>  what "xcrun clang --version" prints; that call
//                         is not in toolLog()
//   FAKE_NO_DSYMUTIL=1    "xcrun -f dsymutil" fails
//   FAKE_FIND=<path>      what "xcrun -f ibtool" prints; each such call is
//                         a line "xcrun-find <sdk>" of toolLog()
//   FAKE_NO_MACABI=1      preprocessing for a macabi target fails
//   FAKE_LINKED=<file>    a link of clang, libtool and lipo copy the file to
//                         their output
//   FAKE_LINK_INPUT=<file>  a link of clang names the file in its
//                           -dependency_info file as one that it read
//
// Returns the bin directory.
std::string makeFakeToolchain();

// The file that the fake tools append their calls to.
std::string toolLog();

// The lines of toolLog() that start with the tool name, such as "clang ".
std::string readToolLog(const std::string &tool);

} // namespace harness

#endif // OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_TOOLCHAIN_H
