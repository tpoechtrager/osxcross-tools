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


#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_INFO_PLIST_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_INFO_PLIST_H

// The Info.plist of a bundle, as Xcode's builtin-infoPlistUtility writes
// it.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "settings/table.h"

namespace exec {

// Adds the keys that Xcode adds to the Info.plist of a product, measured
// with Xcode 26.6 for macOS and iOS: the builds of the SDK and of Xcode
// (DT*), CFBundleSupportedPlatforms, and the minimum system version. For
// iOS and the other platforms also UIDeviceFamily (TARGETED_DEVICE_FAMILY)
// and UIRequiredDeviceCapabilities with the required architectures. These
// and the minimum system version replace what the source has.
// BuildMachineOSBuild comes from MAC_OS_X_PRODUCT_BUILD_VERSION, which only
// a Mac has; it is left out without the setting.
//
// With IS_MACCATALYST = YES, the minimum system version is the macOS one,
// UIDeviceFamily has 2 and 6 (only one for applications), and applications
// get the NSSupports*Termination keys (Xcode 27.3).
void addInfoPlistKeys(plist::Value &dict, const settings::Table &table,
                      const std::string &platform,
                      const std::vector<std::string> &requiredArchs);

// Adds the keys of an Info.plist that Xcode generates
// (GENERATE_INFOPLIST_FILE = YES), as measured with Xcode 26.6, in place
// of those of the source: the CFBundle keys of the product, the
// versions MARKETING_VERSION and CURRENT_PROJECT_VERSION, and a key for
// each INFOPLIST_KEY_<key> setting. Settings with the value YES or NO
// become booleans, the orientations lists, the others strings; a key
// that ends in _iPad ends in ~ipad. Empty settings add no key. An app for
// iphoneos or iphonesimulator gets LSRequiresIPhoneOS.
//
// A list is added to the list of the source. A value that does not fit
// the type in the source, such as a string for a list, is an error.
bool addGeneratedInfoPlistKeys(plist::Value &dict,
                               const settings::Table &table,
                               const std::string &productType,
                               std::string &error);

// Runs builtin-infoPlistUtility with the arguments after its name:
//
//   <source> -producttype <type> [-genpkginfo <PkgInfo>]
//   [-expandbuildsettings] [-format xml|binary] -platform <platform>
//   [-requiredArchitecture <arch>]... [-scanforprivacyfile <path>]...
//   -o <output>
//
// -expandbuildsettings expands the references to build settings in the
// strings. Without -format, the output has the format of the source. With
// GENERATE_INFOPLIST_FILE = YES, the generated keys are added; Apple's
// command line has no option for them either.
// PkgInfo gets CFBundlePackageType and CFBundleSignature ("APPL????").
// False with a message on failure.
bool processInfoPlist(const std::vector<std::string> &args,
                      const settings::Table &table, std::string &error);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_INFO_PLIST_H
