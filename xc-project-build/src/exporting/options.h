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

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXPORTING_OPTIONS_H
#define OSXCROSS_XC_PROJECT_BUILD_EXPORTING_OPTIONS_H

// The property list of -exportOptionsPlist.

#include <map>
#include <string>
#include <vector>

#include "common/base/plist/plist.h"

namespace exporting {

enum Method {
  DEBUGGING,
  RELEASE_TESTING,
  ENTERPRISE,
  APP_STORE_CONNECT,
  VALIDATION,
  DEVELOPER_ID,
  MAC_APPLICATION
};

struct ExportOptions {
  ExportOptions()
      : method(DEBUGGING), stripSwiftSymbols(true), uploadSymbols(true),
        hasManifest(false) {}

  Method method;
  std::string methodName; // the current name, such as "release-testing"
  // Profiles (name or UUID) by bundle identifier or by the path of the app or
  // extension relative to Products/.
  std::map<std::string, std::string> profiles;
  std::string signingCertificate;
  std::string installerCertificate;
  std::string teamID;
  std::string iCloudEnvironment;
  bool stripSwiftSymbols;
  bool uploadSymbols;
  bool hasManifest;
  std::string appURL;
  std::string displayImageURL;
  std::string fullSizeImageURL;
};

// Whether the method is one for Apple's App Store.
bool isAppStore(Method method);

// Whether the export is an installer package: a macOS app for the App Store.
bool makesPackage(Method method, bool macOS);

// Reads the options for an archive of the platform. The methods of iOS and
// macOS differ, and Xcode's older names are accepted. Options that need
// Apple's servers, automatic signing or are not made here are errors; unknown
// keys are warnings. The errors are worded as Xcode's where they are known.
bool parseExportOptions(const plist::Value &plist, bool macOS,
                        ExportOptions &options,
                        std::vector<std::string> &warnings,
                        std::string &error);

} // namespace exporting

#endif // OSXCROSS_XC_PROJECT_BUILD_EXPORTING_OPTIONS_H
