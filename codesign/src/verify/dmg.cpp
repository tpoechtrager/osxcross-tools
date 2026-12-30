/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "verify/dmg.h"

#include "common/codesign/verify/disk-image.h"
#include "dmg/dmg.h"

namespace verify {

Result verifyDiskImage(const util::Bytes &data, const Options &options) {
  return verifyDiskImage(dmg::MemorySource(data), options);
}

Result verifyDiskImage(const dmg::Source &source, const Options &options) {
  Result result;
  dmg::Image image;
  std::string error;

  if (!dmg::parseImage(source, image, error)) {
    result.status = UNSUITABLE;
    result.detail = error;
  } else {
    verifyParsedDiskImage(source, image, options, result);
  }

  return result;
}

} // namespace verify
