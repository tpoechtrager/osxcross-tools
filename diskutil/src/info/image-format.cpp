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

#include <algorithm>

#include "common/base/plist/plist.h"
#include "common/base/udif/trailer.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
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

namespace {

// The trailer of a UDIF image of a version that is read.
bool hasUDIFTrailer(const std::string &path) {
  archive::FileSource file;
  uint8_t koly[udif::TrailerSize];
  std::string error;

  return file.open(path, error) && file.size() >= sizeof(koly) &&
         file.read(file.size() - sizeof(koly), koly, sizeof(koly), error) &&
         udif::hasMagic(koly) && udif::getVersion(koly) == 4 &&
         util::readBE32(koly + udif::HeaderSizeField) == sizeof(koly);
}

// The header of the images that macOS 27 makes: "shdw", version 1, a header
// of 512 bytes. A raw disk can start with "shdw" alone, and the data of a
// UDIF image with anything.
bool isASIF(const std::string &path) {
  static const uint8_t Header[] = {'s', 'h', 'd', 'w', 0, 0, 0, 1, 0, 0, 2, 0};
  util::Bytes start;

  return util::readRegularFileStart(path, start, sizeof(Header),
                                    /*followLinks=*/true) &&
         start.size() == sizeof(Header) &&
         std::equal(start.begin(), start.end(), Header) &&
         !hasUDIFTrailer(path);
}

} // unnamed namespace

const char *getUnsupportedContainer(const std::string &path) {
  if (util::isDirectory(path)) {
    util::Bytes bytes;
    plist::Value list;

    if (util::endsWith(util::asciiLower(path), ".sparsebundle") ||
        (util::readRegularFile(util::joinPath(path, "Info.plist"), bytes,
                               1u << 16, /*followLinks=*/true) &&
         plist::parse(std::string(bytes.begin(), bytes.end()), list) &&
         list["diskimage-bundle-type"].string ==
             "com.apple.diskimage.sparsebundle"))
      return "sparse bundle images";

    return nullptr;
  }

  return isASIF(path) ? "ASIF images" : nullptr;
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
