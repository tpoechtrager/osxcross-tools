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

#ifndef OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_XCFRAMEWORK_H
#define OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_XCFRAMEWORK_H

// Small Mach-O files and libraries for the tests of XCFrameworks.

#include <cstdint>
#include <string>
#include <vector>

#include "test-framework/process.h"

namespace harness {

constexpr uint32_t CPUX8664 = 0x01000007;
constexpr uint32_t CPUARM64 = 0x0100000c;
constexpr uint32_t FileObject = 1;
constexpr uint32_t FileDylib = 6;

// A 64-bit Mach-O file that has only LC_BUILD_VERSION.
std::string makeMachO(uint32_t cpu, uint32_t platform,
                      uint32_t type = FileObject);

// A static library with one object for each file.
std::string makeArchive(const std::vector<std::string> &objects);

// A static library of one object.
std::string makeLibrary(uint32_t cpu, uint32_t platform);

// The directory of the libraries of a test, in its temporary directory.
std::string xcDir();

// Writes a file below xcDir().
void writeInput(const std::string &path, const std::string &content);

// Runs xc-project-build -create-xcframework with the arguments in xcDir().
ut::RunResult createXCFramework(const std::vector<std::string> &args);

// Writes libraries below xcDir(): static libraries in mac/ (universal),
// ios/ and sim/, dylibs in dylib-mac/ and dylib-ios/, frameworks in fw-mac/
// (with versions) and fw-ios/, headers/, plain-headers/ and
// Dyn.framework.dSYM.
void writeLibraries();

// Writes the libraries and makes Greet, Plain and Dyn.xcframework of them
// in the directory 'output'.
void createXCFrameworks(const std::string &output);

} // namespace harness

#endif // OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_XCFRAMEWORK_H
