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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_HDIUTIL_CONVERT_CONVERT_H
#define OSXCROSS_HDIUTIL_CONVERT_CONVERT_H

// hdiutil convert: writes the disk of a UDIF image or of a raw disk image in
// another format. The sectors are copied as they are.

#include <cstdint>
#include <ostream>
#include <string>
#include <vector>

#include "common/formats/image/udif.h"

namespace convert {

struct Options {
  Options()
      : compression(image::UDIF_ZLIB), level(1), tasks(0), raw(false),
        rawSource(false), overwrite(false), quiet(false), plist(false),
        puppetStrings(false) {}

  std::string source;
  std::string image; // with its extension
  uint32_t compression;
  int level;
  unsigned tasks; // threads that compress; 0 for one per processor
  bool raw;       // UDRW: write the sectors without a container
  bool rawSource; // take a source that is not recognized as a raw disk
  bool overwrite;
  bool quiet;
  bool plist;
  bool puppetStrings;
};

// The image is written to a temporary file and renamed when it was checked.
// 'warnings' are also filled if the conversion fails.
bool run(const Options &options, std::ostream &out,
         std::vector<std::string> &warnings, std::string &error);

} // namespace convert

#endif // OSXCROSS_HDIUTIL_CONVERT_CONVERT_H
