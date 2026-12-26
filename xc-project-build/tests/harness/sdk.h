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


#ifndef OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SDK_H
#define OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SDK_H

// SDKs for the tests: directories with an SDKSettings.json, and an xcrun
// script that resolves their names as the xcrun of OSXCross does.

#include <string>

namespace harness {

// Creates <tmpDir>/sdks/<Platform><version>.sdk for macosx26.5 (build
// 25F70, with Mac Catalyst) and iphoneos26.5 (no build) and
// <tmpDir>/bin/xcrun, which answers "xcrun --sdk NAME --show-sdk-path" for
// "macosx", "macosx26.5", "iphoneos" and "iphoneos26.5". Returns the bin
// directory.
std::string makeFakeSDKs();

// The path of the fake SDK of a platform ("macosx", "iphoneos").
std::string fakeSDKPath(const std::string &platform);

} // namespace harness

#endif // OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SDK_H
