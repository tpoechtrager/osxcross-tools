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

#ifndef OSXCROSS_COMMON_BASE_UDIF_TRAILER_H
#define OSXCROSS_COMMON_BASE_UDIF_TRAILER_H

// The trailer of a UDIF disk image (.dmg): the last 512 bytes of the file,
// which start with the magic "koly" (UDIFFileHeader in Apple's
// diskimagerep.cpp). All numbers are big-endian. This header knows the
// layout and nothing else: where the data of an image starts, whether a
// version is acceptable and what a signature must look like are decisions of
// the readers (formats/image/udif.h, and code signing).
//
// The functions take a pointer to the first byte of the trailer, which must
// have TrailerSize bytes (hasMagic() needs only 4).

#include <cstddef>
#include <cstdint>

namespace udif {

constexpr size_t TrailerSize = 512;

// "koly"
constexpr uint32_t Magic = 0x6b6f6c79;

// The offsets of the fields in the trailer.
constexpr size_t VersionField = 4;
constexpr size_t DataForkOffsetField = 24;
constexpr size_t DataForkLengthField = 32;
constexpr size_t XmlOffsetField = 216;
constexpr size_t XmlLengthField = 224;
// In the space that UDIF reserves: where code signing records the offset
// and the length of a signature.
constexpr size_t SignatureOffsetField = 296;
constexpr size_t SignatureLengthField = 304;

// True if the first 4 bytes are the magic.
bool hasMagic(const uint8_t *trailer);

uint32_t getVersion(const uint8_t *trailer);

// The data fork: the offset in the file and the length of the compressed
// blocks.
uint64_t getDataForkOffset(const uint8_t *trailer);
uint64_t getDataForkLength(const uint8_t *trailer);

// The XML property list with the block tables.
uint64_t getXmlOffset(const uint8_t *trailer);
uint64_t getXmlLength(const uint8_t *trailer);

// The signature of code signing: 0 and 0 in an image that is not signed.
uint64_t getSignatureOffset(const uint8_t *trailer);
uint64_t getSignatureLength(const uint8_t *trailer);
void setSignatureOffset(uint8_t *trailer, uint64_t offset);
void setSignatureLength(uint8_t *trailer, uint64_t length);

} // namespace udif

#endif // OSXCROSS_COMMON_BASE_UDIF_TRAILER_H
