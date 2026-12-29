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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_ACTOOL_PROGRAM_OPTIONS_H
#define OSXCROSS_ACTOOL_PROGRAM_OPTIONS_H

#include <string>
#include <vector>

#include "report/report.h"

namespace program {

struct Options {
  bool version = false;
  std::string compileDirectory;
  std::vector<std::string> catalogs;
  std::string platform; // "macosx", "iphoneos" or "iphonesimulator"
  std::string deploymentTarget;
  unsigned targetMajor = 0;
  unsigned targetMinor = 0;
  std::vector<std::string> devices; // "mac", "iphone", "ipad", ...
  bool uikit = false;               // Mac Catalyst
  std::string appIcon;
  std::vector<std::string> alternateAppIcons;
  bool includeAllAppIcons = false;
  // "extension", "host-app" or empty: which app of an iMessage app the
  // stickers icon is for. The product type says it, too.
  std::string stickersRole;
  std::string productType;
  // CFBundleLocalizations in the partial Info.plist.
  bool plistLocalizations = true;
  // False leaves out the PNG files of the icon of an iOS app.
  bool standaloneIcons = true;
  std::string accentColor;
  std::string partialPlist;
  std::string dependencyInfo;
  bool xml = true;
  bool warnings = false;
  bool skipUnsupported = false;

  // With one of these files and a bundle identifier, only the symbol files
  // are written.
  std::string bundleIdentifier;
  std::string swiftSymbols;
  std::string objcSymbols;
  std::string symbolIndex;
  bool symbolExtensions = true;
  std::vector<std::string> symbolFrameworks; // empty for all
};

// Reads the arguments. Errors go into 'report'; --output-format and
// --warnings are read even after one, for the form of the messages.
void parseOptions(const std::vector<std::string> &args, Options &options,
                  report::Report &report);

} // namespace program

#endif // OSXCROSS_ACTOOL_PROGRAM_OPTIONS_H
