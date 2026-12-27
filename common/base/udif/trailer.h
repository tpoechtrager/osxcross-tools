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
constexpr size_t HeaderSizeField = 8;
constexpr size_t FlagsField = 12;
constexpr size_t DataForkOffsetField = 24;
constexpr size_t DataForkLengthField = 32;
// Of an image that is split into several files: the number of this one, from
// 1, and how many there are. 0 and 0 (or 1) for an image in one file.
constexpr size_t SegmentNumberField = 56;
constexpr size_t SegmentCountField = 60;
// The checksums of the data fork and of the whole image, each a type, the
// number of bits and the value.
constexpr size_t DataChecksumField = 80;
constexpr size_t MasterChecksumField = 352;
constexpr size_t XmlOffsetField = 216;
constexpr size_t XmlLengthField = 224;
// In the space that UDIF reserves: where code signing records the offset
// and the length of a signature.
constexpr size_t SignatureOffsetField = 296;
constexpr size_t SignatureLengthField = 304;
// 1 for an image of a partitioned disk, 2 without a partition map.
constexpr size_t ImageVariantField = 488;
constexpr size_t SectorCountField = 492;

// The only checksum type that is read and written here.
constexpr uint32_t ChecksumCRC32 = 2;

struct Checksum {
  uint32_t type; // 0 if there is none
  uint32_t bits;
  uint32_t value; // the first 32 bits
};

// True if the first 4 bytes are the magic.
bool hasMagic(const uint8_t *trailer);

uint32_t getVersion(const uint8_t *trailer);

// The data fork: the offset in the file and the length of the compressed
// blocks.
uint64_t getDataForkOffset(const uint8_t *trailer);
uint64_t getDataForkLength(const uint8_t *trailer);

uint32_t getSegmentNumber(const uint8_t *trailer);
uint32_t getSegmentCount(const uint8_t *trailer);

// The XML property list with the block tables.
uint64_t getXmlOffset(const uint8_t *trailer);
uint64_t getXmlLength(const uint8_t *trailer);

// The signature of code signing: 0 and 0 in an image that is not signed.
uint64_t getSignatureOffset(const uint8_t *trailer);
uint64_t getSignatureLength(const uint8_t *trailer);
void setSignatureOffset(uint8_t *trailer, uint64_t offset);
void setSignatureLength(uint8_t *trailer, uint64_t length);

// Clears the trailer and fills in the magic, version 4, the header size and
// the flag of a flattened image. The setters below complete it.
void initialize(uint8_t *trailer);
void setDataForkOffset(uint8_t *trailer, uint64_t offset);
void setDataForkLength(uint8_t *trailer, uint64_t length);
void setXmlOffset(uint8_t *trailer, uint64_t offset);
void setXmlLength(uint8_t *trailer, uint64_t length);
void setImageVariant(uint8_t *trailer, uint32_t variant);
void setSectorCount(uint8_t *trailer, uint64_t sectors);
uint32_t getImageVariant(const uint8_t *trailer);
uint64_t getSectorCount(const uint8_t *trailer);

// 'field' is DataChecksumField or MasterChecksumField.
Checksum getChecksum(const uint8_t *trailer, size_t field);
void setChecksumCRC32(uint8_t *trailer, size_t field, uint32_t value);

} // namespace udif

#endif // OSXCROSS_COMMON_BASE_UDIF_TRAILER_H
