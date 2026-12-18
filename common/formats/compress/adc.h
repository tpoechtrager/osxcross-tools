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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_ADC_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_ADC_H

// A decoder for ADC (Apple Data Compression), the block type 0x80000004 of
// UDIF disk images from the time of Mac OS X 10.2 and 10.3. ADC is a byte
// oriented LZ77 format without a header, a checksum or an end marker: the
// output ends where the input ends.
//
// A control byte is followed by data:
//   1xxxxxxx          copy the next (x + 1) bytes (1 to 128) to the output
//   01xxxxxx hh ll    copy (x + 4) bytes (4 to 67) from the output, from
//                     (hhll + 1) bytes back
//   00xxxxyy ll       copy (x + 3) bytes (3 to 18) from the output, from
//                     (yyll + 1) bytes back
// The bytes of a copy are taken one after the other, so a copy may overlap
// its own output.

#include <cstddef>
#include <cstdint>
#include <string>

namespace compress {

// Decodes [in, in + inSize) into 'out'. Fails with a message if the input is
// truncated, if a copy reaches back before the start of the output or if the
// output does not fit into 'outCapacity' ("output too large"). 'outSize' is
// how much of 'out' was written.
bool decodeAdc(const uint8_t *in, size_t inSize, uint8_t *out,
               size_t outCapacity, size_t &outSize, std::string &error);

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_ADC_H
