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

#include "verify/verify.h"

#include <algorithm>

#include "common/base/platform/platform.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/image/udif-checksum.h"

namespace verify {

namespace {

const unsigned MaxThreads = 16;

} // unnamed namespace

bool run(const Options &options, std::ostream &out, std::string &error) {
  archive::FileSource file;

  if (!file.open(options.image, error))
    return false;

  image::UdifImage image;
  bool unsupported = false;

  if (!image.open(file, error, &unsupported)) {
    error = unsupported ? error : "image not recognized (" + error + ")";
    return false;
  }

  const image::ChecksumResult result = image::verifyUdif(
      file, image, std::min(platform::getCpuCount(), MaxThreads), error);

  if (result == image::CHECKSUM_UNSUPPORTED ||
      result == image::CHECKSUM_UNREADABLE ||
      result == image::CHECKSUM_MISSING)
    return false;

  const bool valid = result == image::CHECKSUM_VALID;

  if (!options.quiet || !valid)
    out << "hdiutil: verify: checksum of \"" << options.image << "\" is "
        << (valid ? "VALID" : "INVALID") << std::endl;

  // 'error' says what is wrong with a block that cannot be decoded.
  return valid;
}

} // namespace verify
