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

#include "common/formats/compress/adc.h"

#include <cstring>

#include "common/base/util/bytes.h"

namespace compress {

bool decodeAdc(const uint8_t *in, size_t inSize, uint8_t *out,
               size_t outCapacity, size_t &outSize, std::string &error) {
  size_t pos = 0;
  size_t written = 0;
  outSize = 0;

  while (pos < inSize) {
    const uint8_t control = in[pos++];
    size_t length;
    size_t distance = 0;
    bool literal = false;

    if (control & 0x80) {
      length = (control & 0x7f) + 1u;
      literal = true;
    } else if (control & 0x40) {
      if (inSize - pos < 2) {
        error = "truncated ADC data";
        outSize = written;
        return false;
      }

      length = (control & 0x3f) + 4u;
      distance = static_cast<size_t>(util::readBE16(in + pos)) + 1;
      pos += 2;
    } else {
      if (inSize - pos < 1) {
        error = "truncated ADC data";
        outSize = written;
        return false;
      }

      length = ((control & 0x3f) >> 2) + 3u;
      distance = ((static_cast<size_t>(control & 3) << 8) | in[pos]) + 1;
      pos++;
    }

    if (length > outCapacity - written) {
      error = "output too large";
      outSize = written;
      return false;
    }

    if (literal) {
      if (length > inSize - pos) {
        error = "truncated ADC data";
        outSize = written;
        return false;
      }

      memcpy(out + written, in + pos, length);
      pos += length;
      written += length;
      continue;
    }

    if (distance > written) {
      error = "corrupt ADC data";
      outSize = written;
      return false;
    }

    // Byte by byte: the source may overlap the destination.
    for (size_t i = 0; i < length; i++, written++)
      out[written] = out[written - distance];
  }

  outSize = written;
  return true;
}

} // namespace compress
