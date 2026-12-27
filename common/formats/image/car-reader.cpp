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

#include "common/formats/image/car-reader.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/image/car-format.h"
#include "common/formats/image/car-names.h"

namespace image {
namespace {

using namespace car;

const size_t MaxAttributes = 32;

struct Platform {
  const char *name;
  uint32_t schema;
  uint32_t semantics; // of the keys
};

const Platform Platforms[] = {{"macosx", 2, 1},     {"ios", 2, 2},
                              {"macosx-ios", 2, 2}, {"atv", 2, 2},
                              {"watch", 2, 2},      {"vision", 1, 4}};

// The kinds of pixels and parts that a layout comes with.
enum Pixels {
  PIXELS_NONE = 1,
  PIXELS_BITMAP = 2,
  PIXELS_PHOTO = 4, // JPEG and HEIF
  PIXELS_VECTOR = 8,
  PIXELS_DATA = 16
};

struct LayoutInfo {
  uint16_t layout;
  unsigned pixels;
  uint16_t parts[2];
  uint32_t slices; // of a bitmap, or 0
};

const LayoutInfo Layouts[] = {
    {LAYOUT_VECTOR, PIXELS_VECTOR, {PartImage, 42}, 0},
    {LAYOUT_BITMAP, PIXELS_BITMAP | PIXELS_PHOTO, {PartImage, PartIcon}, 1},
    {20, PIXELS_BITMAP | PIXELS_PHOTO, {PartImage, PartIcon}, 3},
    {21, PIXELS_BITMAP | PIXELS_PHOTO, {PartImage, PartIcon}, 3},
    {23, PIXELS_BITMAP | PIXELS_PHOTO, {PartImage, PartIcon}, 3},
    {24, PIXELS_BITMAP | PIXELS_PHOTO, {PartImage, PartIcon}, 3},
    {30, PIXELS_BITMAP | PIXELS_PHOTO, {PartImage, PartIcon}, 9},
    {31, PIXELS_BITMAP | PIXELS_PHOTO, {PartImage, PartIcon}, 9},
    {LAYOUT_DATA, PIXELS_DATA, {PartImage, PartImage}, 0},
    {LAYOUT_ATLAS_LINK, PIXELS_BITMAP, {PartImage, PartIcon}, 0},
    {LAYOUT_ATLAS, PIXELS_BITMAP, {PartImage, PartImage}, 1},
    {LAYOUT_COLOR, PIXELS_NONE, {PartColor, PartColor}, 0},
    {LAYOUT_ICON_SIZES, PIXELS_NONE, {PartIconSizes, PartIconSizes}, 0},
    // The parts of a layered icon.
    {1017, PIXELS_VECTOR, {59, 59}, 0},
    {1019, PIXELS_DATA, {245, 245}, 0},
    {1020, PIXELS_DATA, {246, 246}, 0},
    {1021, PIXELS_NONE, {247, 247}, 0}};

const LayoutInfo *findLayout(uint16_t layout) {
  for (const LayoutInfo &info : Layouts)
    if (info.layout == layout)
      return &info;
  return nullptr;
}

bool hasTag(const util::Bytes &data, size_t at, const char *tag) {
  return data.size() >= at + 4 && !std::memcmp(&data[at], tag, 4);
}

// 0 for bytes that are missing.
uint32_t getNumber(const util::Bytes &data, size_t at) {
  return data.size() >= at + 4 ? util::readLE32(&data[at]) : 0;
}

// The numbers from 'at' are 'values'.
bool hasNumbers(const util::Bytes &data, size_t at,
                const std::vector<uint32_t> &values) {
  if (data.size() < at + 4 * values.size())
    return false;
  for (size_t i = 0; i < values.size(); ++i)
    if (util::readLE32(&data[at + 4 * i]) != values[i])
      return false;
  return true;
}

// UTF-8 that ends with a NUL and is padded with zeros.
bool readText(const util::Bytes &data, size_t at, size_t size,
              std::string &text) {
  const auto begin = data.begin() + at, end = begin + size;
  const auto stop = std::find(begin, end, uint8_t(0));
  text.assign(begin, stop);
  return stop != end &&
         std::all_of(stop, end, [](uint8_t byte) { return !byte; }) &&
         util::isUTF8(text);
}

uint16_t getValue(const CarKey &key, uint16_t attribute) {
  const auto found = key.find(attribute);
  return found == key.end() ? 0 : found->second;
}

bool readTlvs(const util::Bytes &data, size_t end, std::vector<CarTlv> &tlvs) {
  std::set<uint32_t> tags;
  for (size_t at = RenditionHeaderSize; at < end;) {
    if (end - at < 8)
      return false;
    CarTlv tlv;
    tlv.tag = util::readLE32(&data[at]);
    const uint32_t length = util::readLE32(&data[at + 4]);
    at += 8;
    if (length > end - at || !tags.insert(tlv.tag).second)
      return false;
    tlv.value.assign(data.begin() + at, data.begin() + at + length);
    at += length;
    tlvs.push_back(std::move(tlv));
  }
  return true;
}

// The values that are the same in every file of actool, for the TLVs that a
// rendition has. The slice of a converted .icon file can be larger than the
// image, so the positions of slices are not checked.
bool checkTlvs(const CarRendition &rendition, unsigned pixels) {
  const uint32_t opacity = pixels == PIXELS_NONE ? 0 : FullOpacity;
  for (const CarTlv &tlv : rendition.tlvs) {
    const util::Bytes &value = tlv.value;
    bool valid = true;
    switch (tlv.tag) {
    case TLV_SLICES:
      valid = value.size() >= 4 &&
              value.size() - 4 == uint64_t(16) * getNumber(value, 0);
      break;
    case TLV_METRICS:
      valid = value.size() == 28 && hasNumbers(value, 0, {1, 0, 0, 0, 0});
      // JPEG and HEIF images have their size only here and in the slice.
      if (pixels != PIXELS_PHOTO)
        valid =
            valid && hasNumbers(value, 20, {rendition.width, rendition.height});
      break;
    case TLV_BLEND:
      valid = value.size() == 8 && hasNumbers(value, 0, {0, opacity});
      break;
    case TLV_ORIENTATION:
      // A JPEG file keeps the orientation of its Exif data.
      valid = value.size() == 4 &&
              (rendition.format == "JPEG"
                   ? getNumber(value, 0) >= 1 && getNumber(value, 0) <= 8
                   : hasNumbers(value, 0, {1}));
      break;
    case TLV_ROW_SIZE:
      valid = value.size() == 4;
      break;
    }
    if (!valid)
      return false;
  }
  return true;
}

bool hasTags(const std::vector<CarTlv> &tlvs,
             const std::vector<uint32_t> &tags) {
  return tlvs.size() == tags.size() &&
         std::equal(
             tlvs.begin(), tlvs.end(), tags.begin(),
             [](const CarTlv &tlv, uint32_t tag) { return tlv.tag == tag; });
}

bool readColor(const util::Bytes &data, CarColor &color) {
  const uint32_t space = getNumber(data, 8), count = getNumber(data, 12);
  const uint32_t number = space & 0xff;
  if (!hasTag(data, 0, "RLOC") || !hasNumbers(data, 4, {1}) ||
      (space & ~0x1ffu) || number < CAR_SRGB || number > CAR_EXTENDED_GRAY)
    return false;
  color.space = static_cast<CarColorSpace>(number);
  const bool gray = number == CAR_GRAY || number == CAR_EXTENDED_GRAY;
  const size_t end = 16 + 8 * (gray ? 2 : 4);
  if (count != (gray ? 2u : 4u) || data.size() < end)
    return false;
  for (size_t at = 16; at < end; at += 8) {
    const uint64_t bits = util::readLE64(&data[at]);
    double value;
    std::memcpy(&value, &bits, sizeof(value));
    if (!std::isfinite(value))
      return false;
    color.components.push_back(value);
  }
  // actool keeps an alpha outside of 0 to 1; car.h does not write one.
  if (!(space & 0x100))
    return data.size() == end;
  if (!hasTag(data, end, "RLOC") || !hasNumbers(data, end + 4, {1}))
    return false;
  const uint32_t length = getNumber(data, end + 8);
  if (!length || data.size() - end < 12 || data.size() - end - 12 != length)
    return false;
  color.systemName.assign(data.begin() + end + 12, data.end());
  return isAscii(color.systemName) &&
         color.systemName.find('\0') == std::string::npos;
}

bool readSizes(const util::Bytes &data, std::vector<CarIconSize> &sizes) {
  const uint32_t count = getNumber(data, 8);
  if (!hasTag(data, 0, "SISM") || !hasNumbers(data, 4, {1}) || !count ||
      data.size() < 12 || data.size() - 12 != uint64_t(12) * count)
    return false;
  std::set<uint32_t> indexes;
  for (size_t at = 12; at < data.size(); at += 12) {
    const uint32_t index = util::readLE32(&data[at + 8]);
    if (index > UINT16_MAX || !indexes.insert(index).second)
      return false;
    CarIconSize size;
    size.width = util::readLE32(&data[at]);
    size.height = util::readLE32(&data[at + 4]);
    size.index = static_cast<uint16_t>(index);
    sizes.push_back(size);
  }
  return true;
}

bool readType(const util::Bytes &value, std::string &type) {
  return value.size() > 8 &&
         hasNumbers(value, 0, {static_cast<uint32_t>(value.size() - 8), 0}) &&
         value.back() == 0 && readText(value, 8, value.size() - 8, type) &&
         isAscii(type) && type.size() == value.size() - 9;
}

bool readRendition(const util::Bytes &data, CarRendition &rendition,
                   std::string &error) {
  if (data.size() < RenditionHeaderSize || !hasTag(data, 0, "ISTC") ||
      !readText(data, 40, RenditionNameSize, rendition.name)) {
    error = "invalid header of a rendition";
    return false;
  }
  const auto fail = [&](const std::string &reason) {
    error = "rendition " + rendition.name + ": " + reason;
    return false;
  };

  rendition.flags = util::readLE32(&data[8]);
  rendition.width = util::readLE32(&data[12]);
  rendition.height = util::readLE32(&data[16]);
  rendition.scale = util::readLE32(&data[20]);
  rendition.space = util::readLE32(&data[28]);
  const uint32_t layout = util::readLE32(&data[36]);
  const uint32_t tlvSize = util::readLE32(&data[168]);
  // The version, the time, and three fields of unknown meaning.
  if (!hasNumbers(data, 4, {1}) || !hasNumbers(data, 32, {0}) ||
      !hasNumbers(data, 172, {1, 0}) || layout > UINT16_MAX)
    return fail("invalid header");
  rendition.layout = static_cast<uint16_t>(layout);
  if (uint64_t(tlvSize) + util::readLE32(&data[180]) !=
      data.size() - RenditionHeaderSize)
    return fail("the lengths do not match");
  rendition.offset = static_cast<uint32_t>(RenditionHeaderSize + tlvSize);
  if (!readTlvs(data, rendition.offset, rendition.tlvs))
    return fail("invalid TLVs");

  const LayoutInfo *info = findLayout(rendition.layout);
  if (!info)
    return fail("unknown layout " + std::to_string(layout));
  rendition.format.assign(data.begin() + 24, data.begin() + 28);
  std::reverse(rendition.format.begin(), rendition.format.end());
  unsigned pixels = 0;
  if (rendition.format == std::string(4, '\0')) {
    pixels = PIXELS_NONE;
    rendition.format.clear();
  } else if (findPixelInfo(&data[24])) {
    pixels = PIXELS_BITMAP;
  } else if (rendition.format == "JPEG" || rendition.format == "HEIF") {
    pixels = PIXELS_PHOTO;
  } else if (rendition.format == "PDF " || rendition.format == "SVG ") {
    pixels = PIXELS_VECTOR;
  } else if (rendition.format == "DATA") {
    pixels = PIXELS_DATA;
  }
  if (!(info->pixels & pixels))
    return fail("wrong pixel format");
  const uint16_t part = getValue(rendition.key, CAR_PART);
  if (part != info->parts[0] && part != info->parts[1])
    return fail("wrong part " + std::to_string(part));
  if (getValue(rendition.key, CAR_ELEMENT) !=
      (layout == LAYOUT_ATLAS ? ElementAtlas : ElementAsset))
    return fail("wrong element");
  // The intent (0x18), 0x4 for a vector source and 0x100 for a vector image
  // that is kept. The meaning of 0x40 is not known.
  if (rendition.flags & ~0x15cu)
    return fail("unknown flags");
  const uint16_t scale = getValue(rendition.key, CAR_SCALE);
  if (scale > 3 || (!scale && layout != LAYOUT_VECTOR && layout != 1019 &&
                    layout != 1020 && layout != 1021))
    return fail("wrong scale");

  if (!checkTlvs(rendition, pixels))
    return fail("wrong value of a TLV");
  const std::vector<CarTlv> &tlvs = rendition.tlvs;
  const bool noImage = !rendition.width && !rendition.height &&
                       !rendition.space && !rendition.flags && scale == 1;
  if (layout == LAYOUT_COLOR || layout == LAYOUT_ICON_SIZES) {
    const util::Bytes content(data.begin() + rendition.offset, data.end());
    if (!noImage || rendition.scale ||
        !hasTags(tlvs, {TLV_BLEND, TLV_ORIENTATION}) ||
        !(layout == LAYOUT_COLOR ? readColor(content, rendition.color)
                                 : readSizes(content, rendition.sizes)))
      return fail(layout == LAYOUT_COLOR ? "invalid color"
                                         : "invalid icon sizes");
  } else if (layout == LAYOUT_DATA) {
    if (!noImage || rendition.scale != 100 ||
        !hasTags(tlvs, {TLV_BLEND, TLV_TYPE, TLV_ORIENTATION}) ||
        !readType(tlvs[1].value, rendition.type))
      return fail("invalid data");
  } else if (info->slices && pixels == PIXELS_BITMAP) {
    const bool atlas = layout == LAYOUT_ATLAS;
    if (!rendition.width || !rendition.height ||
        rendition.scale != scale * 100u ||
        (rendition.space != findPixelInfo(&data[24])->space &&
         !(rendition.format == "ARGB" &&
           rendition.space == CAR_DISPLAY_P3)))
      return fail("invalid header of a bitmap");
    if (!isValidSize(*findPixelInfo(&data[24]), rendition.width,
                     rendition.height))
      return fail("the bitmap is too large");
    if (!hasTags(tlvs,
                 atlas
                     ? std::vector<uint32_t>{TLV_SLICES, TLV_BLEND,
                                             TLV_ORIENTATION, TLV_ROW_SIZE}
                     : std::vector<uint32_t>{TLV_SLICES, TLV_METRICS, TLV_BLEND,
                                             TLV_ORIENTATION, TLV_ROW_SIZE}) ||
        tlvs.back().value.size() != 4)
      return fail("wrong TLVs of a bitmap");
    if (tlvs[0].value.size() != 4 + 16 * info->slices ||
        !hasNumbers(tlvs[0].value, 0, {info->slices}))
      return fail("wrong number of slices");
  }
  return true;
}

class BytesInput : public compress::StreamInput {
public:
  BytesInput(const uint8_t *data, size_t size) : data(data), size(size) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &) override {
    count = std::min(capacity, size);
    std::copy(data, data + count, buffer);
    data += count;
    size -= count;
    return true;
  }

private:
  const uint8_t *data;
  size_t size;
};

class LimitedSink : public compress::Sink {
public:
  explicit LimitedSink(uint64_t limit) : limit(limit) {}

  bool write(const uint8_t *data, size_t size) override {
    if (size > limit - bytes.size())
      return false;
    bytes.insert(bytes.end(), data, data + size);
    return true;
  }

  util::Bytes bytes;

private:
  uint64_t limit;
};

bool checkChunks(const util::Bytes &data, size_t at, uint32_t count,
                 uint32_t height) {
  uint64_t rows = 0;
  for (; count; --count) {
    if (data.size() - at < ChunkHeaderSize || !hasTag(data, at, "KCBC") ||
        !hasNumbers(data, at + 4, {0, 0}))
      return false;
    const uint32_t part = util::readLE32(&data[at + 12]);
    const uint32_t size = util::readLE32(&data[at + 16]);
    at += ChunkHeaderSize;
    if (!part || size > data.size() - at)
      return false;
    rows += part;
    at += size;
  }
  return at == data.size() && rows == height;
}

// 'data' is the whole block of the rendition.
bool readPixels(const CarRendition &rendition, const PixelInfo &info,
                const util::Bytes &data, util::Bytes &pixels, bool &decoded,
                std::string &error) {
  const size_t start = rendition.offset;
  if (data.size() - start < EnvelopeSize || !hasTag(data, start, "MLEC")) {
    error = "invalid envelope of the pixels";
    return false;
  }
  const uint32_t flags = util::readLE32(&data[start + 4]);
  const uint32_t compression = util::readLE32(&data[start + 8]);
  const uint32_t length = util::readLE32(&data[start + 12]);
  const size_t at = start + EnvelopeSize;
  if (flags & ~(EnvelopeChunked | EnvelopeOpaque)) {
    error = "unknown flags of the pixels";
    return false;
  }
  if (flags & EnvelopeChunked ? !checkChunks(data, at, length, rendition.height)
                              : length != data.size() - at) {
    error = "the lengths of the pixels do not match";
    return false;
  }
  if (flags & EnvelopeChunked ||
      (compression != CAR_UNCOMPRESSED && compression != CAR_GZIP))
    return true;

  const uint64_t row = uint64_t(rendition.width) * info.size;
  const uint32_t stride = util::readLE32(&rendition.tlvs.back().value[0]);
  if (stride < row) {
    error = "the rows are too short";
    return false;
  }
  if (uint64_t(stride) * rendition.height > MaxCarBitmapSize) {
    error = "the bitmap is too large";
    return false;
  }
  const uint64_t size = uint64_t(stride) * rendition.height;
  if (compression == CAR_GZIP) {
    BytesInput input(data.data() + at, length);
    LimitedSink sink(size);
    if (!compress::decodeGzipMember(input, sink, error)) {
      error = "gzip: " + error;
      return false;
    }
    pixels.swap(sink.bytes);
  } else {
    pixels.assign(data.begin() + at, data.end());
  }
  if (pixels.size() != size) {
    error = "wrong number of pixels";
    return false;
  }
  if (stride != row) {
    for (uint32_t y = 1; y < rendition.height; ++y)
      std::copy_n(pixels.begin() + size_t(y) * stride, size_t(row),
                  pixels.begin() + size_t(y) * size_t(row));
    pixels.resize(size_t(row) * rendition.height);
  }
  if (flags & EnvelopeOpaque && !isOpaque(info, pixels)) {
    error = "transparent pixels in an opaque bitmap";
    return false;
  }
  decoded = true;
  return true;
}

const std::vector<std::pair<std::string, uint16_t>> &
getNames(const CarMetadata &metadata) {
  return getCarAppearances(metadata.platform == "macosx" ? CAR_MACOS : CAR_IOS);
}

} // unnamed namespace

CarReader::CarReader(const archive::Source &source)
    : source(source), store(source) {}

bool CarReader::readVariable(const char *name, util::Bytes &data,
                             std::string &error) const {
  const uint32_t block = store.findVariable(name);
  if (!block) {
    error = std::string("the catalog has no ") + name;
    return false;
  }
  return store.readBlock(block, data, error);
}

bool CarReader::readTree(const char *name, archive::BomTree &tree,
                         std::string &error) const {
  const uint32_t block = store.findVariable(name);
  if (!block) {
    error = std::string("the catalog has no ") + name;
    return false;
  }
  if (!store.readTree(block, MaxFacetName, tree, error)) {
    error = std::string(name) + ": " + error;
    return false;
  }
  // Keys of the same length are repeated in the nodes, so that a lookup does
  // not need their blocks.
  bool sameLength = !tree.inlineKeys && !tree.entries.empty();
  for (const archive::BomTreeEntry &entry : tree.entries)
    sameLength = sameLength && entry.key.size() == tree.entries[0].key.size();
  const size_t length = sameLength ? tree.entries[0].key.size() : 0;
  if (!tree.keyedHead ||
      (!tree.inlineKeys &&
       tree.keyLength != (length ? static_cast<int32_t>(length) : -1))) {
    error = std::string(name) + ": the keys are not repeated in the nodes";
    return false;
  }
  return true;
}

bool CarReader::readMetadata(std::string &error) {
  util::Bytes data;
  if (!readVariable("EXTENDED_METADATA", data, error))
    return false;
  if (data.size() != MetadataSize || !hasTag(data, 0, "META") ||
      !readText(data, 4, MetadataStringSize, metadata.thinning) ||
      !readText(data, 260, MetadataStringSize, metadata.deploymentTarget) ||
      !readText(data, 516, MetadataStringSize, metadata.platform) ||
      !readText(data, 772, MetadataStringSize, metadata.producer)) {
    error = "invalid EXTENDED_METADATA";
    return false;
  }
  return true;
}

bool CarReader::readHeader(uint32_t &count, std::string &error) const {
  const Platform *platform = nullptr;
  for (const Platform &known : Platforms)
    if (metadata.platform == known.name)
      platform = &known;
  if (!platform) {
    error = "unknown platform of the catalog: " + metadata.platform;
    return false;
  }
  util::Bytes data;
  if (!readVariable("CARHEADER", data, error))
    return false;
  std::string text;
  // Time, UUID and checksum are 0.
  if (data.size() != HeaderSize || !hasTag(data, 0, "RATC") ||
      !hasNumbers(data, 4, {CoreUIVersion, StorageVersion, 0}) ||
      !readText(data, 20, MainStringSize, text) ||
      !readText(data, 148, VersionStringSize, text) ||
      !hasNumbers(data, 404,
                  {0, 0, 0, 0, 0, platform->schema, 1, platform->semantics})) {
    error = "invalid CARHEADER";
    return false;
  }
  count = util::readLE32(&data[16]);
  return true;
}

bool CarReader::readFormat(std::string &error) {
  util::Bytes data;
  if (!readVariable("KEYFORMAT", data, error))
    return false;
  const uint32_t count = getNumber(data, 8);
  bool valid = hasTag(data, 0, "tmfk") && hasNumbers(data, 4, {0}) &&
               count <= MaxAttributes && data.size() == 12 + 4 * size_t(count);
  for (uint32_t i = 0; valid && i < count; ++i) {
    const uint32_t attribute = util::readLE32(&data[12 + 4 * i]);
    valid = attribute <= UINT16_MAX &&
            std::find(format.begin(), format.end(), attribute) == format.end();
    format.push_back(static_cast<uint16_t>(attribute));
  }
  if (!valid)
    error = "invalid KEYFORMAT";
  return valid;
}

bool CarReader::readRenditions(uint32_t count, std::string &error) {
  archive::BomTree tree;
  if (!readTree("RENDITIONS", tree, error))
    return false;
  if (tree.inlineKeys || tree.entries.size() != count) {
    error = "RENDITIONS does not have the number of renditions in CARHEADER";
    return false;
  }
  std::set<uint32_t> blocks;
  for (const archive::BomTreeEntry &entry : tree.entries) {
    if (entry.key.size() != 2 * format.size()) {
      error = "a key of RENDITIONS has the wrong length";
      return false;
    }
    if (!blocks.insert(entry.value).second) {
      error = "two renditions have the same block";
      return false;
    }
    CarRendition rendition = CarRendition();
    for (size_t i = 0; i < format.size(); ++i)
      if (const uint16_t value = util::readLE16(&entry.key[2 * i]))
        rendition.key[format[i]] = value;
    rendition.block = entry.value;
    util::Bytes data;
    if (!store.readBlock(entry.value, data, error) ||
        !readRendition(data, rendition, error))
      return false;
    renditions.push_back(std::move(rendition));
  }
  return true;
}

bool CarReader::checkFormat(std::string &error) const {
  std::set<uint16_t> used;
  for (const CarRendition &rendition : renditions)
    for (const auto &entry : rendition.key)
      used.insert(entry.first);
  if (format == getKeyFormat(metadata.platform == "macosx", used))
    return true;
  error = "KEYFORMAT does not match the renditions";
  return false;
}

bool CarReader::readAppearances(std::string &error) {
  std::set<uint16_t> used = {0}, known;
  for (const CarRendition &rendition : renditions)
    used.insert(getValue(rendition.key, CAR_APPEARANCE));
  if (metadata.platform == "macosx" && used.size() == 1 &&
      !store.findVariable("APPEARANCEKEYS"))
    return true;

  archive::BomTree tree;
  if (!readTree("APPEARANCEKEYS", tree, error))
    return false;
  for (const archive::BomTreeEntry &entry : tree.entries) {
    const std::string name = util::toString(entry.key);
    util::Bytes data;
    if (!store.readBlock(entry.value, data, error))
      return false;
    const auto &names = getNames(metadata);
    const auto found =
        std::find_if(names.begin(), names.end(),
                     [&](const std::pair<std::string, uint16_t> &appearance) {
                       return appearance.first == name;
                     });
    if (found == names.end() || data.size() != 2 ||
        util::readLE16(&data[0]) != found->second) {
      error = "APPEARANCEKEYS has an unknown appearance";
      return false;
    }
    appearances.push_back(*found);
    known.insert(found->second);
  }
  // actool leaves out "Any" if only the records of icon sizes have it, as for
  // an icon that is only dark.
  std::set<uint16_t> usedByImages = {};
  for (const CarRendition &rendition : renditions)
    if (rendition.layout != LAYOUT_ICON_SIZES)
      usedByImages.insert(getValue(rendition.key, CAR_APPEARANCE));
  if (known != used && known != usedByImages) {
    error = "APPEARANCEKEYS has other appearances than the renditions";
    return false;
  }
  std::sort(appearances.begin(), appearances.end(),
            [](const std::pair<std::string, uint16_t> &a,
               const std::pair<std::string, uint16_t> &b) {
              return a.second < b.second;
            });
  return true;
}

bool CarReader::readFacets(std::string &error) {
  std::set<std::pair<uint16_t, uint16_t>> parts; // with their identifier
  for (const CarRendition &rendition : renditions) {
    const uint16_t identifier = getValue(rendition.key, CAR_IDENTIFIER);
    // Only an atlas belongs to no asset.
    if (!identifier && rendition.layout != LAYOUT_ATLAS) {
      error = "rendition " + rendition.name + ": no identifier";
      return false;
    }
    parts.insert(std::make_pair(identifier, getValue(rendition.key, CAR_PART)));
  }

  archive::BomTree tree;
  if (!readTree("FACETKEYS", tree, error))
    return false;
  std::set<uint16_t> identifiers;
  for (const archive::BomTreeEntry &entry : tree.entries) {
    CarFacet facet;
    facet.name = util::toString(entry.key);
    if (!checkCarName(facet.name, error))
      return false;
    util::Bytes data;
    if (!store.readBlock(entry.value, data, error))
      return false;
    // The hot spot, the number of attributes and the attributes. An app icon
    // of tvOS or visionOS also has a target.
    const size_t count = data.size() < 6 ? 0 : util::readLE16(&data[4]);
    bool valid = (count == 3 || count == 4) && data.size() == 6 + 4 * count &&
                 hasNumbers(data, 0, {0}) &&
                 util::readLE16(&data[6]) == CAR_ELEMENT &&
                 util::readLE16(&data[8]) == ElementAsset &&
                 util::readLE16(&data[10]) == CAR_PART &&
                 util::readLE16(&data[14]) == CAR_IDENTIFIER &&
                 (count == 3 || util::readLE16(&data[18]) == CAR_TARGET);
    if (valid) {
      facet.part = util::readLE16(&data[12]);
      facet.identifier = util::readLE16(&data[16]);
      valid = facet.identifier &&
              parts.count(std::make_pair(facet.identifier, facet.part)) &&
              identifiers.insert(facet.identifier).second;
    }
    if (!valid) {
      error = "invalid facet " + facet.name;
      return false;
    }
    facets.push_back(std::move(facet));
  }
  for (const auto &part : parts)
    if (part.first && !identifiers.count(part.first)) {
      error = "no facet has the identifier " + std::to_string(part.first);
      return false;
    }
  return checkIdentifiers(error);
}

bool CarReader::checkIdentifiers(std::string &error) const {
  // actool numbers a name that shares its hash with another one, and a name
  // that was in NFD on disk, in ways that are not known. A lookup goes through
  // the facets, so every number that is not 0 and unique is valid.
  for (const CarFacet &facet : facets)
    if (decomposeCarName(composeCarName(facet.name)) != facet.name) {
      error = "the name of a facet is not decomposed: " + facet.name;
      return false;
    }
  return true;
}

bool CarReader::readMasks(std::string &error) {
  std::map<uint16_t, std::vector<std::set<uint16_t>>> values;
  for (const CarRendition &rendition : renditions) {
    auto &ofAsset = values[getValue(rendition.key, CAR_IDENTIFIER)];
    ofAsset.resize(format.size());
    for (size_t i = 0; i < format.size(); ++i)
      ofAsset[i].insert(getValue(rendition.key, format[i]));
  }

  archive::BomTree tree;
  if (!readTree("BITMAPKEYS", tree, error))
    return false;
  std::map<uint32_t, uint32_t> blocks;
  if (tree.inlineKeys)
    for (const archive::BomTreeEntry &entry : tree.entries)
      blocks[entry.number] = entry.value;
  if (tree.entries.size() != facets.size() || blocks.size() != facets.size()) {
    error = "BITMAPKEYS does not match the facets";
    return false;
  }
  for (CarFacet &facet : facets) {
    const uint32_t count = static_cast<uint32_t>(format.size());
    const std::string name = "the masks of " + facet.name;
    const auto block = blocks.find(facet.identifier);
    util::Bytes data;
    if (block == blocks.end()) {
      error = name + " are missing";
      return false;
    }
    if (!store.readBlock(block->second, data, error))
      return false;
    if (data.size() != 16 + 4 * size_t(count) ||
        !hasNumbers(data, 0, {1, 0, 4 * (count + 1), count})) {
      error = name + " are invalid";
      return false;
    }
    for (size_t i = 0; i < format.size(); ++i) {
      const uint32_t mask = util::readLE32(&data[16 + 4 * i]);
      const std::set<uint16_t> &used = values[facet.identifier][i];
      uint32_t expected;
      size_t bits = 0;
      for (uint32_t rest = mask; rest; rest &= rest - 1)
        ++bits;
      // It is not known which bit a value above 31 gets.
      if (getMask(format[i], used, expected) ? mask != expected
                                             : bits != used.size()) {
        error = name + " do not match the renditions";
        return false;
      }
      facet.masks.push_back(mask);
    }
  }
  return true;
}

bool CarReader::checkIcons(std::string &error) const {
  // An identifier, an idiom, a subtype and the index of a size.
  const auto getGroup = [](const CarRendition &rendition, uint16_t index) {
    return std::vector<uint16_t>{getValue(rendition.key, CAR_IDENTIFIER),
                                 getValue(rendition.key, CAR_IDIOM),
                                 getValue(rendition.key, CAR_SUBTYPE), index};
  };
  std::map<std::vector<uint16_t>, std::pair<CarIconSize, std::string>> sizes;
  for (const CarRendition &rendition : renditions) {
    if (!rendition.sizes.empty() && getValue(rendition.key, CAR_APPEARANCE)) {
      error = "the icon sizes of " + rendition.name + " have an appearance";
      return false;
    }
    for (const CarIconSize &size : rendition.sizes)
      if (!sizes
               .insert(std::make_pair(getGroup(rendition, size.index),
                                      std::make_pair(size, rendition.name)))
               .second) {
        error = "the icon sizes of " + rendition.name + " are not unique";
        return false;
      }
  }

  // The icons of all appearances share the sizes, and each size has an icon.
  // actool accepts a set with only a dark one.
  std::set<std::vector<uint16_t>> found;
  for (const CarRendition &rendition : renditions) {
    if (getValue(rendition.key, CAR_PART) != PartIcon)
      continue;
    const auto size = sizes.find(
        getGroup(rendition, getValue(rendition.key, CAR_DIMENSION2)));
    // Half a point is left out of the sizes: 83.5 points are 83.
    const uint16_t scale = getValue(rendition.key, CAR_SCALE);
    if (size == sizes.end() || !scale ||
        rendition.width / scale != size->second.first.width ||
        rendition.height / scale != size->second.first.height) {
      error = "the icon " + rendition.name + " has none of the icon sizes";
      return false;
    }
    found.insert(size->first);
  }
  for (const auto &size : sizes)
    if (!found.count(size.first)) {
      error = "an icon size of " + size.second.second + " has no icon";
      return false;
    }
  return true;
}

bool CarReader::open(std::string &error) {
  if (source.size() > MaxCarFileSize) {
    error = "the file is over " + std::to_string(MaxCarFileSize) + " bytes";
    return false;
  }
  uint32_t count;
  return store.open(StoreLayout.alignment, error) && readMetadata(error) &&
         readHeader(count, error) && readFormat(error) &&
         readRenditions(count, error) && checkFormat(error) &&
         readAppearances(error) && readFacets(error) && readMasks(error) &&
         checkIcons(error);
}

bool CarReader::readData(const CarRendition &rendition, util::Bytes &data,
                         bool &decoded, std::string &error) const {
  data.clear();
  decoded = false;
  util::Bytes block;
  if (!store.readBlock(rendition.block, block, error))
    return false;
  const auto fail = [&](const std::string &reason) {
    data.clear();
    error = "rendition " + rendition.name + ": " + reason;
    return false;
  };

  const LayoutInfo *info = findLayout(rendition.layout);
  const PixelInfo *pixels = findPixelInfo(&block[24]);
  if (info && info->slices && pixels) {
    if (!readPixels(rendition, *pixels, block, data, decoded, error))
      return fail(error);
    if (!decoded)
      data.assign(block.begin() + rendition.offset, block.end());
    return true;
  }

  size_t start = rendition.offset;
  decoded =
      rendition.layout == LAYOUT_COLOR || rendition.layout == LAYOUT_ICON_SIZES;
  if (!decoded && hasTag(block, start, "DWAR")) {
    if (block.size() - start < 12 || getNumber(block, start + 4) > 1 ||
        getNumber(block, start + 8) != block.size() - start - 12)
      return fail("the length of the data does not match");
    start += 12;
    decoded = true;
  } else if (rendition.layout == LAYOUT_DATA) {
    return fail("invalid data");
  }
  data.assign(block.begin() + start, block.end());
  return true;
}

namespace {

std::string getAttributeName(uint16_t attribute) {
  static const std::map<uint16_t, std::string> Names = {
      {CAR_ELEMENT, "element"},
      {CAR_PART, "part"},
      {CAR_SIZE, "size"},
      {CAR_DIRECTION, "direction"},
      {CAR_APPEARANCE, "appearance"},
      {CAR_DIMENSION1, "dim1"},
      {CAR_DIMENSION2, "dim2"},
      {CAR_LAYER, "layer"},
      {CAR_SCALE, "scale"},
      {CAR_LOCALIZATION, "localization"},
      {CAR_IDIOM, "idiom"},
      {CAR_SUBTYPE, "subtype"},
      {CAR_IDENTIFIER, "identifier"},
      {CAR_WIDTH_CLASS, "class-h"},
      {CAR_HEIGHT_CLASS, "class-v"},
      {CAR_MEMORY, "memory"},
      {CAR_GRAPHICS, "graphics"},
      {CAR_GAMUT, "gamut"},
      {CAR_TARGET, "target"}};
  const auto found = Names.find(attribute);
  return found == Names.end() ? std::to_string(attribute) : found->second;
}

std::string toHexNumber(uint32_t value) {
  char text[16];
  std::snprintf(text, sizeof(text), "%lx", static_cast<unsigned long>(value));
  return text;
}

// In quotes, with escapes for everything that is not printable ASCII. 'text' is
// valid UTF-8.
std::string quote(const std::string &text) {
  std::string result = "'";
  for (size_t i = 0; i < text.size();) {
    const uint8_t first = static_cast<uint8_t>(text[i]);
    const size_t length = first < 0x80   ? 1
                          : first < 0xe0 ? 2
                          : first < 0xf0 ? 3
                                         : 4;
    uint32_t code = length == 1 ? first : first & (0x7f >> length);
    for (size_t k = 1; k < length; ++k)
      code = code << 6 | (static_cast<uint8_t>(text[i + k]) & 0x3f);
    i += length;
    char escaped[16];
    if (code == '\'' || code == '\\')
      std::snprintf(escaped, sizeof(escaped), "\\%c", static_cast<char>(code));
    else if (code >= 0x20 && code < 0x7f)
      std::snprintf(escaped, sizeof(escaped), "%c", static_cast<char>(code));
    else
      std::snprintf(escaped, sizeof(escaped),
                    code < 0x100     ? "\\x%02lx"
                    : code < 0x10000 ? "\\u%04lx"
                                     : "\\U%08lx",
                    static_cast<unsigned long>(code));
    result += escaped;
  }
  return result + "'";
}

} // unnamed namespace

bool dumpCar(const CarReader &reader, std::string &text, std::string &error) {
  std::string lines;
  size_t undecoded = 0;
  for (const CarRendition &rendition : reader.getRenditions()) {
    util::Bytes data;
    bool decoded;
    if (!reader.readData(rendition, data, decoded, error))
      return false;
    undecoded += !decoded;
    lines += "rendition";
    for (uint16_t attribute : reader.getFormat())
      if (const uint16_t value = getValue(rendition.key, attribute))
        lines +=
            " " + getAttributeName(attribute) + "=" + std::to_string(value);
    std::string format = rendition.format;
    if (format.empty())
      format = "-";
    else if (format.back() == ' ')
      format.erase(format.size() - 1);
    lines += " layout=" + std::to_string(rendition.layout) + " flags=0x" +
             toHexNumber(rendition.flags) + " " +
             std::to_string(rendition.width) + "x" +
             std::to_string(rendition.height) + "@" +
             std::to_string(rendition.scale) + " " + format +
             " space=" + std::to_string(rendition.space) +
             (decoded ? " data=" : " stored=") +
             util::toHex(crypto::hash(crypto::SHA256, data)).substr(0, 16) +
             " name=" + quote(rendition.name);
    if (!rendition.type.empty())
      lines += " " + rendition.type;
    lines += "\n";
  }

  const CarMetadata &metadata = reader.getMetadata();
  text = "platform=" + metadata.platform +
         " deployment=" + metadata.deploymentTarget +
         " renditions=" + std::to_string(reader.getRenditions().size()) +
         " undecoded=" + std::to_string(undecoded) + "\nformat";
  for (uint16_t attribute : reader.getFormat())
    text += " " + getAttributeName(attribute);
  text += "\n";
  for (const auto &appearance : reader.getAppearances())
    text += "appearance " + std::to_string(appearance.second) + " " +
            appearance.first + "\n";
  for (const CarFacet &facet : reader.getFacets()) {
    text += "facet " + std::to_string(facet.identifier) +
            " part=" + std::to_string(facet.part) + " masks=";
    for (size_t i = 0; i < facet.masks.size(); ++i)
      text += (i ? "," : "") + toHexNumber(facet.masks[i]);
    text += " " + quote(facet.name) + "\n";
  }
  text += lines;
  return true;
}

} // namespace image
