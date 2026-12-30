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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_DISKUTIL_INFO_IMAGE_FORMAT_H
#define OSXCROSS_DISKUTIL_INFO_IMAGE_FORMAT_H

#include <string>

#include "common/formats/image/udif.h"

namespace info {

// The formats as diskutil names them.
enum ImageFormat { RAW, UDRO, UDCO, UDZO, UDBZ, ULFO, ULMO };

// Of a UDIF image: by the compression of its blocks; UDRO without one.
ImageFormat getUdifFormat(const image::UdifImage &image);

// What Apple's diskutil reads and ours does not, or null: "ASIF images" or
// "sparse bundle images".
const char *getUnsupportedContainer(const std::string &path);

// Of a UDIF image or a raw disk in a file.
bool getImageFormat(const std::string &path, ImageFormat &format,
                    std::string &error);

} // namespace info

#endif // OSXCROSS_DISKUTIL_INFO_IMAGE_FORMAT_H
