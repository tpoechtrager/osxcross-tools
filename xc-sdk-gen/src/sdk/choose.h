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

#ifndef XC_SDK_GEN_SDK_CHOOSE_H
#define XC_SDK_GEN_SDK_CHOOSE_H

// Which SDKs of a platform become tarballs, and how they are named. This is
// the part of gen_sdk_package.sh that goes through the entries of the SDKs
// directory: the entries that match <prefix>[0-9]*.sdk without "Patch" in
// the name, grouped by the directory that they are or point to. The name
// with the most version components wins in a group (MacOSX27.3.sdk over
// MacOSX27.sdk), the first one if there are several with as many.

#include <string>
#include <utility>
#include <vector>

namespace sdk {

struct SdkChoice {
  std::string name;     // the name of the SDK and of its tarball
  std::string physical; // the directory that has the files
};

// The prefixes of the names of the SDKs of a platform: "MacOS" and "MacOSX"
// for MacOSX, the platform itself for the others.
std::vector<std::string> sdkPrefixes(const std::string &platform);

// 'directories' are the directories in the SDKs directory, 'links' the
// symbolic links in it (name and target, as written). A link that does not
// lead to one of the directories is not used. The result is in the order of
// the first name of each group, names sorted by bytes within a prefix.
std::vector<SdkChoice>
chooseSdks(const std::string &platform,
           const std::vector<std::string> &directories,
           const std::vector<std::pair<std::string, std::string> > &links);

} // namespace sdk

#endif // XC_SDK_GEN_SDK_CHOOSE_H
