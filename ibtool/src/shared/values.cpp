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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "shared/values.h"

#include <cstdio>

namespace shared {

std::string formatNumber(double value) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.17g", value == 0 ? 0.0 : value);
  return text;
}

uint32_t readAutoresizingBits(document::Reader &mask) {
  // In the order of the bits, from 1.
  const char *const names[] = {"flexibleMinX", "widthSizable",
                               "flexibleMaxX", "flexibleMinY",
                               "heightSizable", "flexibleMaxY"};
  uint32_t bits = 0, bit = 1;
  for (const char *name : names) {
    if (mask.yes(name))
      bits |= bit;
    bit <<= 1;
  }
  return bits;
}

void appendNumber(util::Bytes &bytes, size_t number) {
  for (; number >= 0x80; number >>= 7)
    bytes.push_back(static_cast<uint8_t>(number | 0x80));
  bytes.push_back(static_cast<uint8_t>(number));
}

} // namespace shared
