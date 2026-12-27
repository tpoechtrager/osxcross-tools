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

#ifndef OSXCROSS_ACTOOL_COMPILE_DECODE_H
#define OSXCROSS_ACTOOL_COMPILE_DECODE_H

// The PNG files of image and icon sets.

#include <string>

#include "common/formats/image/color-profile.h"
#include "common/formats/image/png.h"
#include "compile/context.h"

namespace compile {

bool isPng(const util::Bytes &data);

// The name of the file in a rendition, cut to what fits at a character.
std::string getRenditionName(const std::string &filename);

// Decodes a PNG of a set within the pixels that a run decodes, and reads its
// colors. 'what' names the file in messages. Returns false after a message.
bool decodeSetPng(Context &context, const resources::CatalogSet &set,
                  const resources::CatalogEntry &entry,
                  const util::Bytes &data, const std::string &what,
                  image::PngImage &png, image::ColorProfile &profile);

// Converts the colors of 'bitmap', which has those of 'profile', and warns
// about what is lost. Returns false after a message.
bool convertSetColors(Context &context, const resources::CatalogSet &set,
                      const std::string &what, uint8_t depth,
                      const image::ColorProfile &profile,
                      image::ColorTarget target, image::Bitmap &bitmap,
                      image::ColorOutput &output);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_DECODE_H
