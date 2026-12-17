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

#ifndef XC_SDK_GEN_SDK_PLATFORMS_H
#define XC_SDK_GEN_SDK_PLATFORMS_H

// The names of the platforms on the command line and in the directories of
// Xcode.

#include <string>
#include <vector>

namespace sdk {

// The platforms in the order of gen_sdk_package.sh.
struct PlatformName {
  const char *option;    // "ios-simulator"
  const char *directory; // "iPhoneSimulator" (iPhoneSimulator.platform)
};

const std::vector<PlatformName> &platformNames();

// "macos, ios, ios-simulator, ..." for messages.
std::string optionList();

// The directory names for a list of option names ("macos", "ios", or
// "all"), in the order given, each once. False, with the unknown name in
// 'unknown', if there is one that is not a platform.
bool platformDirectories(const std::vector<std::string> &options,
                         std::vector<std::string> &directories,
                         std::string &unknown);

// The option name of a directory name; empty if it is not known.
std::string optionOf(const std::string &directory);

} // namespace sdk

#endif // XC_SDK_GEN_SDK_PLATFORMS_H
