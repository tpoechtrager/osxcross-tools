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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/crypto/identity/purpose.h"

#include <string>

namespace identity {
namespace {

const char *const OIDCodeSigning = "1.3.6.1.5.5.7.3.3";

bool hasMarker(const x509::Certificate &leaf, const char *number) {
  return leaf.extensions.count(std::string("1.2.840.113635.100.6.1.") +
                               number) != 0;
}

} // unnamed namespace

bool isCodeSigningCertificate(const x509::Certificate &leaf) {
  return leaf.extendedKeyUsages.count(OIDCodeSigning) != 0 &&
         (leaf.keyUsage & x509::KeyUsageDigitalSignature) != 0;
}

bool hasPurpose(const x509::Certificate &leaf, Purpose purpose, bool macOS) {
  bool marked = false;

  for (const char *number : {"2", "4", "7", "12", "13"})
    marked |= hasMarker(leaf, number);

  if (!marked)
    return true;

  switch (purpose) {
  case DEVELOPMENT:
    return hasMarker(leaf, macOS ? "12" : "2");
  case DISTRIBUTION:
    return hasMarker(leaf, macOS ? "7" : "4");
  case DEVELOPER_ID:
    return macOS && hasMarker(leaf, "13");
  }

  return false;
}

} // namespace identity
