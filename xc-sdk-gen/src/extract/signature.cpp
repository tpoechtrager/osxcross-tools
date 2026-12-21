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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/signature.h"

#include <chrono>

#include "common/formats/archive/xar-signature.h"

namespace extract {

bool checkAppleSignature(const archive::XarReader &xar,
                         const std::string &label, std::string &text,
                         std::string &error) {
  const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  archive::XarSignatureResult result;
  std::string reason;
  const archive::XarSignatureStatus status = archive::verifyXarSignature(
      xar, archive::getAppleSoftwareUpdateTrust(now), result, reason);

  switch (status) {
  case archive::XAR_SIGNATURE_VALID:
    text = archive::describeXarSignature(result, true);
    return true;
  case archive::XAR_SIGNATURE_MISSING:
    error = label + ": not signed: " + reason;
    return false;
  case archive::XAR_SIGNATURE_UNTRUSTED:
    error = label + ": " + reason;
    return false;
  case archive::XAR_SIGNATURE_UNSUPPORTED:
  case archive::XAR_SIGNATURE_INVALID:
    break;
  }

  error = label + ": invalid or unsupported signature: " + reason;
  return false;
}

} // namespace extract
