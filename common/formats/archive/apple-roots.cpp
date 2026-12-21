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

#include "common/formats/archive/apple-roots.h"

#include <cstddef>
#include <cstdint>

namespace archive {

namespace {

struct AppleRoot {
  const char *fileName;
  const uint8_t *der;
  size_t size;
};

// Made by fetch-roots.sh in the build directory: AppleRoot0, AppleRoot1,
// ... and the table AppleRoots.
#include "apple-roots/apple-roots.inc"

} // unnamed namespace

std::vector<AppleRootCertificate> getAppleRootCertificates() {
  std::vector<AppleRootCertificate> roots;

  for (const AppleRoot &root : AppleRoots) {
    AppleRootCertificate certificate;
    certificate.fileName = root.fileName;
    certificate.der.assign(root.der, root.der + root.size);
    roots.push_back(certificate);
  }

  return roots;
}

} // namespace archive
