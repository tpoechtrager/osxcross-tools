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

#ifndef OSXCROSS_ACTOOL_COMPILE_ICONS_H
#define OSXCROSS_ACTOOL_COMPILE_ICONS_H

// App icons: the app icon set that --app-icon names, with the .icns file, the
// PNG files and the Info.plist keys that go with it, and the .iconset folders.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "compile/compile.h"
#include "compile/context.h"

namespace compile {

// The files next to Assets.car that an app icon set of that name can have.
std::vector<std::string> getAppIconFileNames(const Context &context,
                                             const std::string &name);

// Adds the app icon set 'set' and returns the number of renditions. 'omitted'
// are indexes of entries that were left out already. An alternate icon, which
// an app can switch to, has no files next to Assets.car and no keys of its own.
size_t addAppIcon(Context &context, image::CarWriter &writer,
                  const resources::CatalogSet &set,
                  const std::vector<size_t> &omitted, unsigned unassignedFiles,
                  std::vector<LooseFile> &loose, plist::Value &partialPlist,
                  bool alternate);

// Names the alternate icons in the keys that addAppIcon() wrote for an iOS
// app.
void addAlternateIconKeys(const std::vector<std::string> &names,
                          plist::Value &partialPlist);

// Adds a .iconset folder, which actool compiles for macOS as the images of an
// app icon.
size_t addIconFolder(Context &context, image::CarWriter &writer,
                     const resources::CatalogSet &set,
                     const std::vector<size_t> &omitted,
                     unsigned unassignedFiles);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_ICONS_H
