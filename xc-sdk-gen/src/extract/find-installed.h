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

#ifndef XC_SDK_GEN_EXTRACT_FIND_INSTALLED_H
#define XC_SDK_GEN_EXTRACT_FIND_INSTALLED_H

// Finding the Xcode or Command Line Tools of this Mac when no input is given.
// The first of these is taken:
//
//  1. DEVELOPER_DIR, if it is set: Apple's own override, so an explicit
//     choice (an Xcode or the Command Line Tools);
//  2. the Xcode that xcode-select has chosen: the target of the link
//     /var/db/xcode_select_link, if it is an Xcode (the link is read, neither
//     xcode-select nor xcrun is run);
//  3. the newest Xcode in /Applications (Xcode*.app) by the version in
//     Contents/version.plist, and one with "beta" in its name only if there is
//     no other;
//  4. /Library/Developer/CommandLineTools.
//
// An Xcode comes before the tools, as it has more SDKs. The other
// installations that are found are reported, so that the user can pass one of
// them. /Volumes is not searched: the tool reads a .dmg itself.

#include <string>
#include <vector>

#include "extract/report.h"

namespace extract {

// Where the places of the system are, for the tests to point elsewhere.
struct SearchLocations {
  SearchLocations() : hasDeveloperDir(false) {}

  // The environment of this process (DEVELOPER_DIR) and the real system.
  static SearchLocations system();

  // Put in front of /Applications, /var/db and /Library, which are the places
  // of the system.
  std::string root;
  // DEVELOPER_DIR is set and not empty; it is used as it is.
  bool hasDeveloperDir;
  std::string developerDir;
};

struct Installation {
  Installation() : tools(false), beta(false) {}

  // What to pass as the input (with the root of the locations).
  std::string path;
  // For the messages: the path without the root, and the name
  // ("Xcode-16.4.app", "Command Line Tools").
  std::string display;
  std::string name;
  std::string version; // empty if it is not known
  bool tools;
  bool beta;
};

struct Found {
  Installation chosen;
  // Why it was chosen, for the message: "DEVELOPER_DIR", "xcode-select", ...
  std::string reason;
  std::vector<Installation> others;
};

// Fails with a message if there is nothing to take, or if DEVELOPER_DIR is not
// an Xcode or Command Line Tools directory.
bool findInstalled(const SearchLocations &locations, Found &found,
                   std::string &error);

// Says what was taken and what else is installed, at the normal level.
void reportFound(const Found &found, Reporter &report);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_FIND_INSTALLED_H
