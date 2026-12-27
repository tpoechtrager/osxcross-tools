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

#ifndef OSXCROSS_ACTOOL_COMPILE_IMAGES_H
#define OSXCROSS_ACTOOL_COMPILE_IMAGES_H

// The renditions of an image set: PNG images decoded into premultiplied 8-bit
// pixels, JPEG files as they are.

#include <vector>

#include "compile/compile.h"
#include "compile/context.h"
#include "compile/selection.h"

namespace compile {

// Adds the images of 'choices' and returns the number of renditions. A JPEG
// file for macOS before 10.10 goes into 'loose' and not into the catalog.
size_t addImages(Context &context, image::CarWriter &writer,
                 const resources::CatalogSet &set,
                 const std::vector<Choice> &choices,
                 std::vector<LooseFile> &loose);

// Adds a file next to Assets.car, as actool writes what old systems cannot
// load from it. A name with a '/' or one that is taken is not supported.
bool addLooseFile(Context &context, const resources::CatalogSet &set,
                  const resources::CatalogEntry &entry, const std::string &name,
                  util::Bytes &data, std::vector<LooseFile> &loose);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_IMAGES_H
