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

#include "dmg/dmg.h"
#include "common/codesign/signature/embedded.h"

namespace verify {

Result verifyDiskImage(const util::Bytes &data, const Options &options) {
  Result result;
  dmg::Image image;
  signature::EmbeddedSignature embedded;
  std::string error;

  if (!dmg::parseImage(data, image, error)) {
    result.status = UNSUITABLE;
    result.detail = error;
  } else if (!options.external && !image.signatureSize) {
    result.status = NOT_SIGNED;
  } else if (!(options.external
                   ? options.external->read(0, embedded, error)
                   : dmg::readDiskImageSignature(data, image, embedded,
                                                       error))) {
    result.status = INVALID;
    result.detail = error;
  } else {
    Components components;
    components.hasRepSpecific = true;
    components.repSpecific = image.trailer;
    checkSignature(data.data(), image.dataEnd, embedded, components, options,
                   result);
  }

  return result;
}

} // namespace verify
