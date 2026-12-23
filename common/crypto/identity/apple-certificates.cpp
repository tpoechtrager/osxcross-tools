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

#include "common/crypto/identity/apple-certificates.h"

#include <cstddef>
#include <cstdint>

namespace identity {

namespace {

struct AppleRoot {
  const char *fileName;
  const uint8_t *der;
  size_t size;
};

// Made by fetch-roots.sh in the build directory: the tables AppleRoots and
// AppleIntermediates.
#include "apple-roots/apple-roots.inc"

#include "apple-roots/apple-intermediates.inc"

template <size_t n>
std::vector<util::Bytes> getCertificates(const AppleRoot (&table)[n]) {
  std::vector<util::Bytes> certificates;

  for (const AppleRoot &entry : table)
    certificates.emplace_back(entry.der, entry.der + entry.size);

  return certificates;
}

} // unnamed namespace

std::vector<util::Bytes> getAppleIntermediates() {
  return getCertificates(AppleIntermediates);
}

std::vector<util::Bytes> getAppleRoots() { return getCertificates(AppleRoots); }

} // namespace identity
