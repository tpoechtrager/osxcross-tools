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

#include "info/image-format.h"

#include "common/formats/archive/file-source.h"
#include "common/formats/image/disk-copy.h"

namespace info {

ImageFormat getUdifFormat(const image::UdifImage &image) {
  for (const image::UdifBlock &block : image.blocks()) {
    switch (block.type) {
    case image::UDIF_ADC:
      return UDCO;
    case image::UDIF_ZLIB:
      return UDZO;
    case image::UDIF_BZIP2:
      return UDBZ;
    case image::UDIF_LZFSE:
      return ULFO;
    case image::UDIF_LZMA:
      return ULMO;
    }
  }

  return UDRO;
}

bool getImageFormat(const std::string &path, ImageFormat &format,
                    std::string &error) {
  archive::FileSource file;
  image::DiskFile type;

  if (!file.open(path, error) ||
      !image::classifyDiskFile(file, type, error))
    return false;

  format = RAW;

  if (type != image::DISK_UDIF)
    return true;

  image::UdifImage udif;

  if (!udif.open(file, error))
    return false;

  format = getUdifFormat(udif);
  return true;
}

} // namespace info
