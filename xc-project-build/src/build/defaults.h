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


#ifndef OSXCROSS_XC_PROJECT_BUILD_BUILD_DEFAULTS_H
#define OSXCROSS_XC_PROJECT_BUILD_BUILD_DEFAULTS_H

// The default values of build settings, below everything that a project
// sets. They are written as references to other settings, so that a
// project that changes one setting changes those that derive from it, as
// in Xcode. The values come from what Apple's xcodebuild 26.6 shows with
// -showBuildSettings for tools, libraries, frameworks, applications and
// bundles on macOS, and for a tool with -sdk iphoneos; the Xcode version is
// that of 27.3. Only settings that the build uses are here.

#include <string>

#include "sdk/sdk.h"
#include "settings/table.h"

namespace build {

// The Xcode that the settings and -version report.
extern const char *const XcodeVersion;      // "27.3"
extern const char *const XcodeBuildVersion; // "27C47"

const char *const UnitTestProductType =
    "com.apple.product-type.bundle.unit-test";

// Settings for every target: the layout of the build directories, the
// names of products and the defaults of the build.
void pushDefaults(settings::Table &table);

// The settings of a product type ("com.apple.product-type.tool"): its
// Mach-O type, file names, wrapper layout and install path. An aggregate
// target (empty type) has no product and is not signed. A target is not
// installed (SKIP_INSTALL) if the INSTALL_PATH of the project
// (projectInstallPath, null if the project has none) is empty, or if the
// project has none and the type gives none.
void pushProductTypeDefaults(const std::string &productType,
                             const sdk::Platform &platform,
                             const std::string *projectInstallPath,
                             settings::Table &table);

// The value of -swift-version that SWIFT_VERSION selects, which Xcode shows
// as EFFECTIVE_SWIFT_VERSION: "4", "4.2", "5" or "6" for values such as
// "4.0", "5.9" and "6". Empty for a value that Xcode refuses.
std::string getSwiftLanguageVersion(const std::string &setting);

// The default of SUPPORTS_MACCATALYST for a target with an iOS SDK: apps and
// app extensions have to set it (measured with Xcode 27.3).
bool supportsCatalystByDefault(const std::string &productType);

// True if xc-project-build can build targets of this product type.
bool isSupportedProductType(const std::string &productType);

// True for the product types of apps.
bool isApplication(const std::string &productType);

// What a product type has beyond its settings. The fields that do not apply
// are nullptr.
struct ProductExtras {
  const char *identifier;
  // The setting with the path of the program that the product gets instead of
  // one that is linked from sources, a program of Apple's from Xcode or the
  // SDK.
  const char *stubSetting;
  // The name of the program in the folders, whatever the setting names.
  const char *stubName;
  // A folder of the product that gets the same program, and one of an archive.
  const char *stubFolder;
  const char *archiveFolder;
  // An asset catalog next to the program, which the product compiles with its
  // own, and the app icon in it.
  const char *stubCatalog;
  const char *stubIcon;
  // Keys of Info.plist that are true.
  const char *infoKeys[2];
  // The first deployment target with which Xcode does not build the type, and
  // why.
  const char *removedIn;
  const char *removedReason;
};

// nullptr for a product type without them.
const ProductExtras *getProductExtras(const std::string &productType);

// The entitlement that every program of the product type has, with the
// value true, or nullptr.
const char *getDefaultEntitlement(const std::string &productType);

// The platform that the settings are for: the one of PLATFORM_NAME, or Mac
// Catalyst.
const sdk::Platform *getPlatform(const settings::Table &table);

// The settings of a platform: architectures, EFFECTIVE_PLATFORM_NAME and
// the default deployment target, which is the version of the SDK.
void pushPlatformDefaults(const sdk::Platform &platform,
                          const std::string &sdkVersion,
                          settings::Table &table);

// Values that Xcode adds to settings of the project instead of replacing
// them: HEADER_SEARCH_PATHS starts with $(BUILT_PRODUCTS_DIR)/include,
// FRAMEWORK_SEARCH_PATHS and LIBRARY_SEARCH_PATHS with
// $(BUILT_PRODUCTS_DIR), and so does SWIFT_INCLUDE_PATHS if it is set.
// Pushed above the command line.
void pushImplicitSettings(settings::Table &table);

// The settings of Mac Catalyst that do not depend on the levels below the
// command line: the deployment targets and the search paths of
// System/iOSSupport. Pushed above the command line, after pushSDKSettings.
void pushCatalystSettings(const sdk::SDK &sdk, settings::Table &table);

// The settings that describe the SDK itself (SDKROOT, SDK_NAME, ...).
// They are pushed above everything else: SDKROOT becomes the path of the
// SDK whatever name the project gives.
void pushSDKSettings(const sdk::SDK &sdk, settings::Table &table);

} // namespace build

#endif // OSXCROSS_XC_PROJECT_BUILD_BUILD_DEFAULTS_H
