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

#ifndef XC_SDK_GEN_EXTRACT_PLAN_H
#define XC_SDK_GEN_EXTRACT_PLAN_H

// From the index and the platforms that were asked for to the tarballs that
// are made: their names and what goes into them.

#include <string>
#include <vector>

#include "extract/index.h"

namespace extract {

struct OutputPlan {
  OutputPlan()
      : directory(0), libcxx(false), man(false), ownLibcxx(false),
        toolchainLibcxx(false), toolchainMan(false), package(false),
        bytes(0) {}

  std::string platform; // "MacOSX"
  std::string name;     // "MacOSX27.3.sdk"
  std::string fileName; // "MacOSX27.3.sdk.tar.xz"
  size_t directory;     // the index of the SDK directory with the files
  bool libcxx;          // the libc++ headers of the toolchain are added
  bool man;             // the manual pages of the toolchain are added
  // For the listing: the SDK has libc++ headers of its own, and the input has
  // libc++ headers and manual pages of a toolchain (an old Xcode has none).
  bool ownLibcxx;
  bool toolchainLibcxx;
  bool toolchainMan;
  bool package;         // an installer package that is copied as it is
  uint64_t bytes;       // the data of its files
};

struct Plan {
  std::string app;
  std::string label; // from the index; empty: the application
  std::vector<OutputPlan> outputs;
  // What the user should know: a platform that this Xcode does not have.
  std::vector<std::string> warnings;
};

// The application directory that gen_sdk_package.sh takes: the first of the
// Xcode*.app directories by name that does not have "beta" in it, or else
// the first one. Empty if there is none.
std::string chooseApp(const std::vector<std::string> &apps);

// 'platforms' are the names of the platforms in the Xcode directories
// ("MacOSX", "iPhoneOS"). Fails if there is no Xcode application and no
// installer package of an SDK of macOS (an old disk image). With
// 'needMacOS', it also fails if there is no SDK of macOS, as the script does
// when it asked for it; a missing SDK of another platform is a warning.
// 'extension' is what follows the name of an SDK in the name of its tarball.
bool makePlan(const Index &index, const std::vector<std::string> &platforms,
              bool needMacOS, Plan &plan, std::string &error,
              const std::string &extension = ".tar.xz");

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_PLAN_H
