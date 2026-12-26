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


#ifndef OSXCROSS_XC_PROJECT_BUILD_SDK_SDK_H
#define OSXCROSS_XC_PROJECT_BUILD_SDK_SDK_H

// SDKs and platforms. An SDK is found by its name ("macosx",
// "macosx26.5", "iphoneos") through the xcrun of OSXCross, or by its path,
// and described by its SDKSettings.json (or SDKSettings.plist).

#include <map>
#include <string>
#include <vector>

namespace sdk {

// What xc-project-build knows of a platform. The values for macosx and
// iphoneos are those of Xcode 26.6; the others follow the same pattern.
struct Platform {
  const char *name;              // PLATFORM_NAME: "macosx"
  const char *displayName;       // PLATFORM_DISPLAY_NAME: "macOS"
  const char *familyName;        // PLATFORM_FAMILY_NAME: "macOS"
  const char *effectiveName;     // EFFECTIVE_PLATFORM_NAME: "" or
                                 // "-iphoneos"
  const char *deploymentSetting; // DEPLOYMENT_TARGET_SETTING_NAME
  const char *tripleSystem;      // SWIFT_PLATFORM_TARGET_PREFIX: "macos"
  const char *tripleEnvironment; // "simulator" or ""
  const char *archsStandard;     // ARCHS_STANDARD
  const char *archs32Bit;        // ARCHS_STANDARD_32_BIT
  const char *archs32And64Bit;   // ARCHS_STANDARD_32_64_BIT
  const char *validArchs;        // VALID_ARCHS
  const char *preferredArch;     // PLATFORM_PREFERRED_ARCH
  const char *supportedPlatforms; // SUPPORTED_PLATFORMS of a target
  const char *variant;           // "" or "maccatalyst"
  const char *platformFilter;    // of files and dependencies: "ios"
};

// The platform of that name, or nullptr.
const Platform *findPlatform(const std::string &name);

// Mac Catalyst: the variant of macosx for iOS code. It has the name, SDKs
// and bundle layout of macosx, and the triple and deployment target of iOS.
// getPlatforms() does not list it.
const Platform &getCatalystPlatform();

// All known platforms.
const std::vector<Platform> &getPlatforms();

// What a macOS SDK says about Mac Catalyst (SupportedTargets.iosmac and
// VersionMap.iOSMac_macOS). The versions are iOS versions.
struct CatalystSupport {
  CatalystSupport() : available(false) {}

  bool available; // the SDK also has System/iOSSupport
  std::string defaultTarget;
  std::string minimumTarget;
  std::string maximumTarget;
  std::map<std::string, std::string> macOSVersions; // by iOS version
};

struct SDK {
  std::string path;
  std::string canonicalName; // "macosx26.5"
  std::string version;       // "26.5"
  std::string displayName;   // "macOS 26.5"
  // ProductBuildVersion of System/Library/CoreServices/SystemVersion.plist
  // ("25F70"); empty if the SDK has no such file.
  std::string productBuildVersion;
  // The range of deployment targets for the platform of the SDK, from
  // SupportedTargets; empty if the SDK does not give it.
  std::string minimumDeploymentTarget; // "12.0"
  std::string maximumDeploymentTarget; // "27.3.99"
  const Platform *platform; // from the canonical name
  CatalystSupport catalyst;
};

// The platform name of an SDK name: "macosx26.5" -> "macosx".
std::string getPlatformName(const std::string &sdkName);

// Reads SDKSettings.json or SDKSettings.plist of the SDK directory, and
// the version of SystemVersion.plist. False
// with a message if neither can be read, or the SDK has no canonical name
// of a known platform.
bool readSDK(const std::string &path, SDK &sdk, std::string &error);

// Finds an SDK by an absolute path or by a name, which "xcrun --sdk NAME
// --show-sdk-path" resolves. False with a message if it cannot be found.
bool findSDK(const std::string &nameOrPath, SDK &sdk, std::string &error);

// The SDKs that xcrun finds for the known platforms and those next to
// them in the same directory, without symbolic links, sorted by platform
// name as -showsdks lists them and then by version.
std::vector<SDK> listSDKs();

// Compares versions such as 10.13 and 12.0. False for an empty version.
bool isVersionAtLeast(const std::string &version, const std::string &other);

// A version as a number with two digits for the minor and patch versions,
// using only the first 'components' parts: "26.5" -> "260500" with 2 or 3
// (SDK_VERSION_MINOR, SDK_VERSION_ACTUAL), "260000" with 1
// (SDK_VERSION_MAJOR).
std::string formatVersionNumber(const std::string &version, int components);

} // namespace sdk

#endif // OSXCROSS_XC_PROJECT_BUILD_SDK_SDK_H
