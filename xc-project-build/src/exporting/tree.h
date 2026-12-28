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

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXPORTING_TREE_H
#define OSXCROSS_XC_PROJECT_BUILD_EXPORTING_TREE_H

// The copy of the app of an archive and the code in it.

#include <string>
#include <vector>

namespace exporting {

// Copies the app to 'to', which must not exist, so that nothing that changes
// the copy can reach the archive: every file is a new one, and a symbolic
// link that is absolute or leads out of the app is an error, as is a file
// that is neither a file, a directory nor a link.
bool copyApp(const std::string &from, const std::string &to,
             std::string &error);

// Something in the app that is signed on its own.
struct Unit {
  Unit() : bundle(false), provisionable(false), appClip(false) {}

  std::string path;     // absolute
  std::string relative; // below the app, empty for the app itself
  std::string executable; // the Mach-O file of the unit
  bool bundle;          // else a single Mach-O file
  bool provisionable;   // an app, app extension or XPC service
  bool appClip;         // AppClips/<name>.app of an iOS app
};

// The code of the app, each unit after those inside it and the app last. A
// framework is one unit with its current version. An iOS app may have one App
// Clip in AppClips/. System extensions and other versions of a framework are
// not supported and are errors.
bool findUnits(const std::string &app, std::vector<Unit> &units,
               std::string &error);

} // namespace exporting

#endif // OSXCROSS_XC_PROJECT_BUILD_EXPORTING_TREE_H
