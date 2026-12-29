/***********************************************************************
 *  OSXCross actool                                                    *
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

#ifndef OSXCROSS_ACTOOL_COMPILE_STICKERS_ICONS_H
#define OSXCROSS_ACTOOL_COMPILE_STICKERS_ICONS_H

// Stickers icon sets (.stickersiconset), the app icon of an iMessage app.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "compile/compile.h"
#include "compile/context.h"

namespace compile {

// The files next to Assets.car that a stickers icon set of that name can have.
std::vector<std::string> getStickersIconFileNames(const Context &context,
                                                  const std::string &name);

// Adds the stickers icon set that --app-icon names and returns the number of
// renditions. 'omitted' are indexes of entries that were left out already. The
// role decides what is written: the PNG files of the Messages extension, or the
// icons of the app that holds it. macOS gets nothing.
size_t addStickersIcon(Context &context, image::CarWriter &writer,
                       const resources::CatalogSet &set,
                       const std::vector<size_t> &omitted,
                       unsigned unassignedFiles, std::vector<LooseFile> &loose,
                       plist::Value &partialPlist);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_STICKERS_ICONS_H
