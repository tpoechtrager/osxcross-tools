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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_CAR_FORMAT_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_CAR_FORMAT_H

// Values of compiled asset catalogs that the writer (car.h) and the reader
// (car-reader.h) share. The trees and the block table are big-endian, all
// other numbers little-endian. Tags are written as the file has them.

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/bom-store.h"
#include "common/formats/image/car.h"

namespace image {
namespace car {

const archive::BomStoreLayout StoreLayout = {/*alignment=*/16,
                                             /*minimumSlots=*/256,
                                             /*slotMultiple=*/8};
const archive::BomTreeLayout TreeLayout = {4096, archive::BOM_KEYS_REPEATED,
                                           256};
const archive::BomTreeLayout MaskTreeLayout = {1024, archive::BOM_KEYS_INLINE,
                                               64};

const size_t HeaderSize = 436;
const size_t MainStringSize = 128;
const size_t VersionStringSize = 256;
const uint32_t CoreUIVersion = 1011;
const uint32_t StorageVersion = 17;
const size_t MetadataSize = 1028;
const size_t MetadataStringSize = 256;

// CAR_ELEMENT
const uint16_t ElementAsset = 85;
const uint16_t ElementAtlas = 9;

// CAR_PART
const uint16_t PartImage = 181; // and data
const uint16_t PartColor = 217;
const uint16_t PartIconSizes = 218;
const uint16_t PartIcon = 220;

// The bytes of the longest name of an asset in NFD, the key of its facet.
const size_t MaxFacetName = 4096;

const size_t RenditionHeaderSize = 184;
const size_t RenditionNameSize = 128;

enum Layout {
  LAYOUT_VECTOR = 9,
  LAYOUT_BITMAP = 12,
  LAYOUT_DATA = 1000,
  LAYOUT_ATLAS_LINK = 1003,
  LAYOUT_ATLAS = 1004,
  LAYOUT_COLOR = 1009,
  LAYOUT_ICON_SIZES = 1010
};

enum Tlv {
  TLV_SLICES = 1001,
  TLV_METRICS = 1003,
  TLV_BLEND = 1004,
  TLV_TYPE = 1005,
  TLV_ORIENTATION = 1006,
  TLV_ROW_SIZE = 1007
};

// The envelope of pixels: "MLEC", flags, compression, and the length of the
// data, or the number of chunks. A chunk is "KCBC", two zeros, its number of
// rows, its length and its data.
const size_t EnvelopeSize = 16;
const size_t ChunkHeaderSize = 20;
const uint32_t EnvelopeChunked = 1;
const uint32_t EnvelopeOpaque = 2;

// The gzip header of actool: no name, no time, system 3 (Unix).
const uint8_t GzipSystem = 3;
const size_t GzipSystemOffset = 9;

// The bit in a mask of a value of CAR_SUBTYPE that is a screen size or Mac
// Catalyst, or -1 for other values, which have the bit of their number.
int getSubtypeBit(uint16_t subtype);

// The attributes of the keys in their order, for macOS or the other platforms.
// 'used' are the attributes that have a value other than 0 in a rendition;
// some others are always there.
std::vector<uint16_t> getKeyFormat(bool mac, const std::set<uint16_t> &used);

// The mask of an attribute in BITMAPKEYS, which has a bit for each value that
// the renditions of an asset have. Fails for values without a bit.
bool getMask(uint16_t attribute, const std::set<uint16_t> &values,
             uint32_t &mask);

// Not more than 'maxSize' bytes of UTF-8 without a NUL.
bool isValidText(const std::string &text, size_t maxSize);
bool isAscii(const std::string &text);

// The bits of a float 1.0.
const uint32_t FullOpacity = 0x3f800000;

struct PixelInfo {
  char tag[5];
  size_t size;      // of a pixel
  size_t alphaSize; // the alpha is the last part of a pixel
  uint32_t space;   // CarColorSpace
};

const PixelInfo &getPixelInfo(CarPixelFormat format);
// Null for other formats; 'tag' has 4 bytes.
const PixelInfo *findPixelInfo(const uint8_t *tag);

// The size is inside of the limits of car.h. Neither side is 0.
bool isValidSize(const PixelInfo &info, uint32_t width, uint32_t height);

bool isOpaque(const PixelInfo &info, const util::Bytes &pixels);

} // namespace car
} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_CAR_FORMAT_H
