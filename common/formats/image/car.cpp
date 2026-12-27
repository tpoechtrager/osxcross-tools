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

#include "common/formats/image/car.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <set>

#include "common/formats/archive/source.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/image/car-format.h"
#include "common/formats/image/car-names.h"

namespace image {
namespace {

using namespace car;

typedef std::vector<std::pair<std::string, uint16_t>> Names;

const char PixelsTooLarge[] = "the bitmap is too large: ";

// The order of the attributes in the key format. Those that are not needed are
// there only if a rendition has a value other than 0. Four more that actool
// can write, 26, 27 and the target, are never used here.
struct FormatEntry {
  uint16_t attribute;
  bool needed;
};

const FormatEntry MacFormat[] = {
    {CAR_APPEARANCE, true}, {CAR_LOCALIZATION, true}, {CAR_ELEMENT, true},
    {CAR_PART, true},       {CAR_SIZE, true},         {CAR_DIRECTION, false},
    {CAR_IDENTIFIER, true}, {CAR_DIMENSION2, false},  {CAR_LAYER, true},
    {CAR_SCALE, true},      {CAR_GAMUT, false}};

const FormatEntry MobileFormat[] = {
    {CAR_APPEARANCE, true},   {CAR_LOCALIZATION, true},
    {CAR_SCALE, true},        {CAR_IDIOM, true},
    {CAR_SUBTYPE, true},      {CAR_DIMENSION2, false},
    {CAR_GAMUT, false},       {CAR_DIRECTION, false},
    {CAR_WIDTH_CLASS, false}, {CAR_HEIGHT_CLASS, false},
    {CAR_IDENTIFIER, true},   {CAR_ELEMENT, true},
    {CAR_PART, true}};

const char *getPlatform(CarProfile profile) {
  switch (profile) {
  case CAR_MACOS:
    return "macosx";
  case CAR_IOS:
    return "ios";
  case CAR_CATALYST:
    return "macosx-ios";
  }
  return "";
}

std::vector<FormatEntry> getFormat(CarProfile profile) {
  if (profile == CAR_MACOS)
    return std::vector<FormatEntry>(std::begin(MacFormat), std::end(MacFormat));
  return std::vector<FormatEntry>(std::begin(MobileFormat),
                                  std::end(MobileFormat));
}

bool isSupported(CarProfile profile, uint16_t attribute, uint16_t value) {
  const bool mac = profile == CAR_MACOS;
  switch (attribute) {
  case CAR_APPEARANCE:
    for (const auto &appearance : getCarAppearances(profile))
      if (appearance.second == value)
        return true;
    return false;
  case CAR_SCALE:
    return value >= 1 && value <= (mac ? 2 : 3);
  case CAR_IDIOM:
    return !mac && (value <= 2 || value == 4 || value == 6);
  case CAR_SUBTYPE:
    return !mac && value == SubtypeLargePhone;
  case CAR_GAMUT:
    return value == 1;
  case CAR_DIRECTION:
    return value == 4 || value == 5;
  case CAR_WIDTH_CLASS:
  case CAR_HEIGHT_CLASS:
    return !mac && value <= 2;
  case CAR_DIMENSION2:
    // Larger numbers have no bit in the mask.
    return value >= 1 && value <= 31;
  default:
    return false;
  }
}

uint32_t getMask(uint16_t attribute, const std::set<uint16_t> &values) {
  if (attribute == CAR_APPEARANCE || attribute == CAR_ELEMENT ||
      attribute == CAR_PART || attribute == CAR_IDENTIFIER)
    return 0xffffffff;
  uint32_t mask = 0;
  for (uint16_t value : values)
    mask |=
        uint32_t(1) << (attribute == CAR_SUBTYPE && value == SubtypeLargePhone
                            ? SubtypeLargePhoneBit
                            : value);
  return mask;
}

uint16_t getValue(const CarKey &key, uint16_t attribute) {
  const auto found = key.find(attribute);
  return found == key.end() ? 0 : found->second;
}

void appendLE16(util::Bytes &bytes, uint16_t value) {
  bytes.resize(bytes.size() + 2);
  util::writeLE16(&bytes[bytes.size() - 2], value);
}

void appendLE32(util::Bytes &bytes, uint32_t value) {
  bytes.resize(bytes.size() + 4);
  util::writeLE32(&bytes[bytes.size() - 4], value);
}

void appendTag(util::Bytes &bytes, const char *tag) {
  bytes.insert(bytes.end(), tag, tag + 4);
}

void appendDouble(util::Bytes &bytes, double value) {
  uint64_t bits;
  static_assert(sizeof(bits) == sizeof(value), "64-bit double");
  std::memcpy(&bits, &value, sizeof(bits));
  bytes.resize(bytes.size() + 8);
  util::writeLE64(&bytes[bytes.size() - 8], bits);
}

// 'text' is shorter than the field.
void appendText(util::Bytes &bytes, const std::string &text, size_t size) {
  util::append(bytes, text);
  bytes.resize(bytes.size() + size - text.size());
}

void appendTlv(util::Bytes &tlvs, Tlv tag, const util::Bytes &value) {
  appendLE32(tlvs, tag);
  appendLE32(tlvs, static_cast<uint32_t>(value.size()));
  util::append(tlvs, value);
}

util::Bytes numbers(const std::vector<uint32_t> &values) {
  util::Bytes bytes;
  for (uint32_t value : values)
    appendLE32(bytes, value);
  return bytes;
}

// The bits of a float 1.0.
const uint32_t FullOpacity = 0x3f800000;

struct RenditionHeader {
  uint32_t flags;
  uint32_t width;
  uint32_t height;
  uint32_t scale;     // times 100
  const char *format; // as in the file: reversed
  uint32_t space;
  Layout layout;
  std::string name;
};

util::Bytes makeRendition(const RenditionHeader &header,
                          const util::Bytes &tlvs, const util::Bytes &data) {
  util::Bytes bytes;
  bytes.reserve(RenditionHeaderSize + tlvs.size() + data.size());
  appendTag(bytes, "ISTC");
  util::append(bytes, numbers({1, header.flags, header.width, header.height,
                               header.scale}));
  appendTag(bytes, header.format);
  appendLE32(bytes, header.space);
  appendLE32(bytes, 0); // the time
  appendLE32(bytes, header.layout);
  appendText(bytes, header.name, RenditionNameSize);
  util::append(bytes, numbers({static_cast<uint32_t>(tlvs.size()), 1, 0,
                               static_cast<uint32_t>(data.size())}));
  util::append(bytes, tlvs);
  util::append(bytes, data);
  return bytes;
}

struct PixelInfo {
  const char *name; // reversed
  size_t size;
  size_t alphaSize;
  uint32_t space;
};

const PixelInfo &getPixelInfo(CarPixelFormat format) {
  static const PixelInfo Infos[] = {{"BGRA", 4, 1, CAR_SRGB},
                                    {" 8AG", 2, 1, CAR_GRAY},
                                    {"WBGR", 8, 2, CAR_EXTENDED_SRGB},
                                    {"61AG", 4, 2, CAR_EXTENDED_GRAY}};
  return Infos[format];
}

bool isOpaque(const CarBitmap &bitmap) {
  const PixelInfo &info = getPixelInfo(bitmap.format);
  static const uint8_t Full8[] = {0xff};
  static const uint8_t FullHalf[] = {0x00, 0x3c}; // 1.0
  const uint8_t *full = info.alphaSize == 1 ? Full8 : FullHalf;
  for (size_t at = info.size; at <= bitmap.pixels.size(); at += info.size)
    if (std::memcmp(&bitmap.pixels[at - info.alphaSize], full, info.alphaSize))
      return false;
  return true;
}

// An envelope without chunks.
bool makeEnvelope(const CarBitmap &bitmap, util::Bytes &bytes,
                  std::string &error) {
  CarCompression compression = bitmap.compression;
  util::Bytes compressed;
  switch (compression) {
  case CAR_UNCOMPRESSED:
    break;
  case CAR_GZIP:
    if (!compress::encodeGzipBlock(compress::GzipDefaultLevel,
                                   bitmap.pixels.data(), bitmap.pixels.size(),
                                   compressed, error))
      return false;
    compressed[GzipSystemOffset] = GzipSystem;
    if (compressed.size() >= bitmap.pixels.size())
      compression = CAR_UNCOMPRESSED;
    break;
  default:
    error = "unknown compression of a bitmap";
    return false;
  }

  const util::Bytes &data =
      compression == CAR_UNCOMPRESSED ? bitmap.pixels : compressed;
  appendTag(bytes, "MLEC");
  util::append(bytes, numbers({isOpaque(bitmap) ? EnvelopeOpaque : 0,
                               static_cast<uint32_t>(compression),
                               static_cast<uint32_t>(data.size())}));
  util::append(bytes, data);
  return true;
}

bool isValidText(const std::string &text, size_t maxSize) {
  return text.size() <= maxSize && text.find('\0') == std::string::npos;
}

archive::BomTreePair addPair(archive::BomStoreWriter &store,
                             const util::Bytes &key, const util::Bytes &value) {
  archive::BomTreePair pair;
  pair.key = store.add(key);
  pair.value = store.add(value);
  return pair;
}

} // unnamed namespace

const Names &getCarAppearances(CarProfile profile) {
  static const Names Mac = {{"NSAppearanceNameSystem", 0},
                            {"NSAppearanceNameDarkAqua", 1},
                            {"NSAppearanceNameAccessibilitySystem", 3},
                            {"NSAppearanceNameAccessibilityDarkAqua", 6},
                            {"NSAppearanceNameAqua", 8},
                            {"ISAppearanceTintable", 10}};
  static const Names Mobile = {{"UIAppearanceAny", 0},
                               {"UIAppearanceDark", 1},
                               {"UIAppearanceHighContrastAny", 2},
                               {"UIAppearanceHighContrastDark", 3},
                               {"UIAppearanceLight", 4},
                               {"ISAppearanceTintable", 10}};
  return profile == CAR_MACOS ? Mac : Mobile;
}

size_t getCarPixelSize(CarPixelFormat format) {
  return getPixelInfo(format).size;
}

CarWriter::CarWriter(const CarOptions &options) : options(options) {}

bool CarWriter::checkAsset(const std::string &name, Kind kind,
                           std::string &asset, std::string &error) const {
  if (!checkCarName(name, error))
    return false;
  asset = composeCarName(name);
  const auto found = assets.find(asset);
  if (found != assets.end() && found->second != kind) {
    error = "two kinds of assets have the name " + asset;
    return false;
  }
  return true;
}

bool CarWriter::checkKey(const CarKey &key,
                         const std::vector<uint16_t> &allowed,
                         std::string &error) const {
  for (const auto &entry : key) {
    if (!entry.second)
      continue;
    if (std::find(allowed.begin(), allowed.end(), entry.first) ==
            allowed.end() ||
        !isSupported(options.profile, entry.first, entry.second)) {
      error = "unsupported value " + std::to_string(entry.second) +
              " of the attribute " + std::to_string(entry.first);
      return false;
    }
  }
  return true;
}

void CarWriter::add(Kind kind, uint16_t part, Rendition &rendition) {
  for (auto entry = rendition.key.begin(); entry != rendition.key.end();) {
    if (entry->second)
      ++entry;
    else
      entry = rendition.key.erase(entry);
  }
  rendition.key[CAR_ELEMENT] = ElementAsset;
  rendition.key[CAR_PART] = part;
  if (kind == COLOR || kind == DATA || part == PartIconSizes)
    rendition.key[CAR_SCALE] = 1;
  assets[rendition.asset] = kind;
  renditions.push_back(std::move(rendition));
}

bool CarWriter::addColor(const std::string &name, const CarKey &key,
                         const CarColor &color, std::string &error) {
  Rendition rendition = Rendition();
  if (!checkAsset(name, COLOR, rendition.asset, error) ||
      !checkKey(key, {CAR_APPEARANCE, CAR_IDIOM, CAR_GAMUT}, error))
    return false;
  if (rendition.asset.size() > MaxCarRenditionName) {
    error = "the name of a color is longer than 127 bytes: " + rendition.asset;
    return false;
  }

  const bool gray = color.space == CAR_GRAY || color.space == CAR_EXTENDED_GRAY;
  bool valid = color.space >= CAR_SRGB && color.space <= CAR_EXTENDED_GRAY &&
               color.components.size() == (gray ? 2u : 4u);
  for (double component : color.components)
    valid = valid && std::isfinite(component);
  valid = valid && color.components.back() >= 0 &&
          color.components.back() <= 1 && isValidText(color.systemName, 255);
  if (!valid) {
    error = "invalid color: " + name;
    return false;
  }

  util::Bytes data;
  appendTag(data, "RLOC");
  const bool isSystem = !color.systemName.empty();
  util::append(data, numbers({1, color.space | (isSystem ? 0x100u : 0u),
                              static_cast<uint32_t>(color.components.size())}));
  for (double component : color.components)
    appendDouble(data, component);
  if (isSystem) {
    appendTag(data, "RLOC");
    util::append(data,
                 numbers({1, static_cast<uint32_t>(color.systemName.size())}));
    util::append(data, color.systemName);
  }

  util::Bytes tlvs;
  appendTlv(tlvs, TLV_BLEND, numbers({0, 0}));
  appendTlv(tlvs, TLV_ORIENTATION, numbers({1}));
  const RenditionHeader header = {
      0, 0, 0, 0, "\0\0\0\0", 0, LAYOUT_COLOR, rendition.asset};
  rendition.key = key;
  rendition.bytes = makeRendition(header, tlvs, data);
  add(COLOR, PartColor, rendition);
  return true;
}

bool CarWriter::encodeBitmap(const CarKey &key, const CarBitmap &bitmap,
                             util::Bytes &bytes, std::string &error) const {
  if (bitmap.fileName.empty() ||
      !isValidText(bitmap.fileName, MaxCarRenditionName)) {
    error = "the name of a bitmap is empty or longer than 127 bytes: " +
            bitmap.fileName;
    return false;
  }
  if (!bitmap.width || !bitmap.height) {
    error = "the bitmap is empty: " + bitmap.fileName;
    return false;
  }
  const uint64_t count = uint64_t(bitmap.width) * bitmap.height;
  const PixelInfo &info = getPixelInfo(bitmap.format);
  if (bitmap.width > MaxCarDimension || bitmap.height > MaxCarDimension ||
      count > MaxCarPixels || count * info.size > MaxCarBitmapSize) {
    error = PixelsTooLarge + bitmap.fileName;
    return false;
  }
  if (bitmap.pixels.size() != count * info.size) {
    error = "wrong number of pixels: " + bitmap.fileName;
    return false;
  }
  const uint16_t scale = getValue(key, CAR_SCALE);
  if (!scale) {
    error = "the bitmap has no scale: " + bitmap.fileName;
    return false;
  }

  util::Bytes data;
  if (!makeEnvelope(bitmap, data, error))
    return false;

  util::Bytes tlvs;
  appendTlv(tlvs, TLV_SLICES, numbers({1, 0, 0, bitmap.width, bitmap.height}));
  appendTlv(tlvs, TLV_METRICS,
            numbers({1, 0, 0, 0, 0, bitmap.width, bitmap.height}));
  appendTlv(tlvs, TLV_BLEND, numbers({0, FullOpacity}));
  appendTlv(tlvs, TLV_ORIENTATION, numbers({1}));
  appendTlv(tlvs, TLV_ROW_SIZE,
            numbers({static_cast<uint32_t>(bitmap.width * info.size)}));
  const RenditionHeader header = {static_cast<uint32_t>(bitmap.intent) << 3,
                                  bitmap.width,
                                  bitmap.height,
                                  scale * 100u,
                                  info.name,
                                  info.space,
                                  LAYOUT_BITMAP,
                                  bitmap.fileName};
  bytes = makeRendition(header, tlvs, data);
  return true;
}

bool CarWriter::addPixels(const std::string &name, Kind kind, const CarKey &key,
                          const CarBitmap &bitmap, std::string &error) {
  Rendition rendition = Rendition();
  if (!checkAsset(name, kind, rendition.asset, error) ||
      !encodeBitmap(key, bitmap, rendition.bytes, error))
    return false;
  rendition.key = key;
  rendition.width = bitmap.width;
  rendition.height = bitmap.height;
  add(kind, kind == ICON ? PartIcon : PartImage, rendition);
  return true;
}

bool CarWriter::addBitmap(const std::string &name, const CarKey &key,
                          const CarBitmap &bitmap, std::string &error) {
  return checkKey(key,
                  {CAR_APPEARANCE, CAR_SCALE, CAR_IDIOM, CAR_GAMUT,
                   CAR_DIRECTION, CAR_WIDTH_CLASS, CAR_HEIGHT_CLASS},
                  error) &&
         addPixels(name, BITMAP, key, bitmap, error);
}

bool CarWriter::addIcon(const std::string &name, const CarKey &key,
                        const CarBitmap &bitmap, std::string &error) {
  if (!checkKey(key,
                {CAR_APPEARANCE, CAR_SCALE, CAR_IDIOM, CAR_SUBTYPE, CAR_GAMUT,
                 CAR_DIMENSION2},
                error))
    return false;
  if (bitmap.intent != CAR_ORIGINAL) {
    error = "an icon is not a template: " + bitmap.fileName;
    return false;
  }
  return addPixels(name, ICON, key, bitmap, error);
}

bool CarWriter::addData(const std::string &name, const CarKey &key,
                        const CarData &data, std::string &error) {
  Rendition rendition = Rendition();
  if (!checkAsset(name, DATA, rendition.asset, error) ||
      !checkKey(key, {}, error))
    return false;
  if (data.type.empty() || !isValidText(data.type, 255)) {
    error = "invalid type of the data " + name;
    return false;
  }
  if (data.data.size() > UINT32_MAX - 4096) {
    error = "the data is too large: " + name;
    return false;
  }

  util::Bytes type = numbers({static_cast<uint32_t>(data.type.size() + 1), 0});
  appendText(type, data.type, data.type.size() + 1);
  util::Bytes tlvs;
  appendTlv(tlvs, TLV_BLEND, numbers({0, FullOpacity}));
  appendTlv(tlvs, TLV_TYPE, type);
  appendTlv(tlvs, TLV_ORIENTATION, numbers({1}));
  util::Bytes content;
  appendTag(content, "DWAR");
  util::append(content, numbers({0, static_cast<uint32_t>(data.data.size())}));
  util::append(content, data.data);
  const RenditionHeader header = {
      0, 0, 0, 100, "ATAD", 0, LAYOUT_DATA, "CoreStructuredImage"};
  rendition.key = key;
  rendition.bytes = makeRendition(header, tlvs, content);
  add(DATA, PartImage, rendition);
  return true;
}

bool CarWriter::addIconSizes(const std::string &name, const CarKey &key,
                             const std::vector<CarIconSize> &sizes,
                             std::string &error) {
  Rendition rendition = Rendition();
  if (!checkAsset(name, ICON, rendition.asset, error) ||
      !checkKey(key, {CAR_IDIOM, CAR_SUBTYPE}, error))
    return false;
  if (rendition.asset.size() > MaxCarRenditionName) {
    error = "the name of an icon is longer than 127 bytes: " + rendition.asset;
    return false;
  }

  std::set<uint16_t> indexes;
  for (const CarIconSize &size : sizes)
    if (!size.width || !size.height ||
        !isSupported(options.profile, CAR_DIMENSION2, size.index) ||
        !indexes.insert(size.index).second) {
      error =
          "invalid size " + std::to_string(size.index) + " of the icon " + name;
      return false;
    }
  if (sizes.empty()) {
    error = "the icon has no sizes: " + name;
    return false;
  }

  util::Bytes data;
  appendTag(data, "SISM");
  util::append(data, numbers({1, static_cast<uint32_t>(sizes.size())}));
  for (const CarIconSize &size : sizes)
    util::append(data, numbers({size.width, size.height, size.index}));
  util::Bytes tlvs;
  appendTlv(tlvs, TLV_BLEND, numbers({0, 0}));
  appendTlv(tlvs, TLV_ORIENTATION, numbers({1}));
  const RenditionHeader header = {
      0, 0, 0, 0, "\0\0\0\0", 0, LAYOUT_ICON_SIZES, rendition.asset};
  rendition.key = key;
  rendition.bytes = makeRendition(header, tlvs, data);
  rendition.sizes = sizes;
  add(ICON, PartIconSizes, rendition);
  return true;
}

bool CarWriter::checkIcons(std::string &error) const {
  // An asset, its idiom, its subtype and the index of a size.
  typedef std::pair<std::string, std::vector<uint16_t>> Size;
  const auto getSize = [](const Rendition &rendition, uint16_t index) {
    return Size(rendition.asset, {getValue(rendition.key, CAR_IDIOM),
                                  getValue(rendition.key, CAR_SUBTYPE), index});
  };

  std::map<Size, CarIconSize> sizes;
  for (const Rendition &rendition : renditions)
    for (const CarIconSize &size : rendition.sizes)
      sizes[getSize(rendition, size.index)] = size;
  std::set<Size> found;
  for (const Rendition &rendition : renditions) {
    if (getValue(rendition.key, CAR_PART) != PartIcon)
      continue;
    const uint16_t index = getValue(rendition.key, CAR_DIMENSION2);
    const uint32_t scale = getValue(rendition.key, CAR_SCALE);
    const auto size = sizes.find(getSize(rendition, index));
    // Half a point is left out of the sizes: 83.5 points are 83.
    if (size == sizes.end() || rendition.width / scale != size->second.width ||
        rendition.height / scale != size->second.height) {
      error = "an icon has none of the sizes of " + rendition.asset;
      return false;
    }
    if (!getValue(rendition.key, CAR_APPEARANCE))
      found.insert(size->first);
  }
  for (const auto &size : sizes)
    if (!found.count(size.first)) {
      error = "a size of the icon " + size.first.first + " has no bitmap";
      return false;
    }
  return true;
}

bool CarWriter::write(compress::Sink &output, std::string &error) const {
  if (renditions.empty()) {
    error = "the catalog is empty";
    return false;
  }
  if (!isValidText(options.producer, MainStringSize - 1) ||
      !isValidText(options.deploymentTarget, MetadataStringSize - 1) ||
      !isValidText(options.thinning, MetadataStringSize - 1)) {
    error = "a text of the metadata is too long";
    return false;
  }
  std::vector<std::string> names;
  for (const auto &asset : assets)
    names.push_back(asset.first);
  std::map<std::string, uint16_t> identifiers;
  if (!checkIcons(error) || !assignCarIdentifiers(names, identifiers, error))
    return false;

  // The values of each attribute.
  std::map<uint16_t, std::set<uint16_t>> used;
  for (const Rendition &rendition : renditions)
    for (const auto &entry : rendition.key)
      used[entry.first].insert(entry.second);
  std::vector<uint16_t> format;
  for (const FormatEntry &entry : getFormat(options.profile))
    if (entry.needed || used.count(entry.attribute))
      format.push_back(entry.attribute);

  // The keys as bytes, and for the masks the values of each asset.
  std::map<util::Bytes, const Rendition *> sorted;
  std::map<uint16_t, std::vector<std::set<uint16_t>>> values;
  for (const Rendition &rendition : renditions) {
    const uint16_t identifier = identifiers[rendition.asset];
    std::vector<std::set<uint16_t>> &ofAsset = values[identifier];
    ofAsset.resize(format.size());
    util::Bytes key;
    for (size_t i = 0; i < format.size(); ++i) {
      const uint16_t value = format[i] == CAR_IDENTIFIER
                                 ? identifier
                                 : getValue(rendition.key, format[i]);
      appendLE16(key, value);
      ofAsset[i].insert(value);
    }
    if (!sorted.insert(std::make_pair(key, &rendition)).second) {
      error = "two renditions of " + rendition.asset + " have the same key";
      return false;
    }
  }

  archive::BomStoreWriter store(StoreLayout);
  const auto addVariable = [&](const char *name, uint32_t block) {
    return store.addVariable(name, block, error);
  };
  const auto addTree = [&](const char *name,
                           const archive::BomTreeLayout &layout,
                           const std::vector<archive::BomTreePair> &pairs) {
    uint32_t head;
    return store.addTree(layout, pairs, head, error) && addVariable(name, head);
  };

  const bool mac = options.profile == CAR_MACOS;
  util::Bytes header;
  appendTag(header, "RATC");
  util::append(header, numbers({CoreUIVersion, StorageVersion, 0,
                                static_cast<uint32_t>(renditions.size())}));
  appendText(header, options.producer, MainStringSize);
  appendText(header, options.producer, VersionStringSize);
  header.resize(header.size() + 16); // the UUID
  // The checksum, the schema, the color space and the meaning of the keys.
  util::append(header, numbers({0, 2, 1, mac ? 1u : 2u}));
  if (!addVariable("CARHEADER", store.add(header)))
    return false;

  std::vector<archive::BomTreePair> pairs;
  for (const auto &entry : sorted) {
    archive::BomTreePair pair;
    pair.key = store.add(entry.first);
    // The renditions outlive the store.
    pair.value =
        store.add(std::make_shared<archive::MemorySource>(entry.second->bytes));
    pairs.push_back(pair);
  }
  if (!addTree("RENDITIONS", TreeLayout, pairs))
    return false;

  std::map<std::string, util::Bytes> facets;
  for (const auto &asset : assets) {
    uint16_t part = PartImage;
    if (asset.second == COLOR)
      part = PartColor;
    else if (asset.second == ICON)
      part = PartIcon;
    util::Bytes facet;
    for (uint16_t value :
         {uint16_t(0), uint16_t(0), uint16_t(3), uint16_t(CAR_ELEMENT),
          ElementAsset, uint16_t(CAR_PART), part, uint16_t(CAR_IDENTIFIER),
          identifiers[asset.first]})
      appendLE16(facet, value);
    facets[decomposeCarName(asset.first)] = facet;
  }
  pairs.clear();
  for (const auto &facet : facets)
    pairs.push_back(addPair(store, util::toBytes(facet.first), facet.second));
  if (!addTree("FACETKEYS", TreeLayout, pairs))
    return false;

  std::set<uint16_t> appearances = used[CAR_APPEARANCE];
  if (!mac || !appearances.empty()) {
    appearances.insert(0);
    std::map<std::string, util::Bytes> table;
    for (const auto &appearance : getCarAppearances(options.profile))
      if (appearances.count(appearance.second))
        appendLE16(table[appearance.first], appearance.second);
    pairs.clear();
    for (const auto &appearance : table)
      pairs.push_back(
          addPair(store, util::toBytes(appearance.first), appearance.second));
    if (!addTree("APPEARANCEKEYS", TreeLayout, pairs))
      return false;
  }

  util::Bytes keyFormat;
  appendTag(keyFormat, "tmfk");
  util::append(keyFormat, numbers({0, static_cast<uint32_t>(format.size())}));
  for (uint16_t attribute : format)
    appendLE32(keyFormat, attribute);
  if (!addVariable("KEYFORMAT", store.add(keyFormat)))
    return false;

  util::Bytes metadata;
  appendTag(metadata, "META");
  for (const std::string &text :
       {options.thinning, options.deploymentTarget,
        std::string(getPlatform(options.profile)), options.producer})
    appendText(metadata, text, MetadataStringSize);
  if (!addVariable("EXTENDED_METADATA", store.add(metadata)))
    return false;

  pairs.clear();
  for (const auto &asset : values) {
    const uint32_t count = static_cast<uint32_t>(format.size());
    util::Bytes masks = numbers({1, 0, 4 * (count + 1), count});
    for (size_t i = 0; i < format.size(); ++i)
      appendLE32(masks, getMask(format[i], asset.second[i]));
    archive::BomTreePair pair;
    pair.key = asset.first;
    pair.value = store.add(masks);
    pairs.push_back(pair);
  }
  return addTree("BITMAPKEYS", MaskTreeLayout, pairs) &&
         store.write(output, error);
}

} // namespace image
