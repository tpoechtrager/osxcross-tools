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

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXPORTING_EXPORT_H
#define OSXCROSS_XC_PROJECT_BUILD_EXPORTING_EXPORT_H

// -exportArchive.

#include <string>
#include <vector>

namespace exporting {

struct ExportCommand {
  ExportCommand() : timestamps(true) {}

  std::string archivePath;
  std::string exportPath;
  std::string optionsPath; // -exportOptionsPlist
  std::vector<std::string> profilePaths; // named ones
  std::string codesign;
  std::string productbuild;
  std::vector<std::string> keychains;
  bool timestamps;
};

// Exports the archive and prints what Apple's xcodebuild prints. Returns its
// exit status: 0, 65 for an archive that cannot be read or signed, 70 for
// options that cannot be used.
int runExport(const ExportCommand &command);

} // namespace exporting

#endif // OSXCROSS_XC_PROJECT_BUILD_EXPORTING_EXPORT_H
