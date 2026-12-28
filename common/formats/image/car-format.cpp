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

#include "common/formats/image/car-format.h"

#include <algorithm>
#include <cstring>
#include <iterator>

#include "common/base/util/text.h"

namespace image {
namespace car {
namespace {

// In the order of CarPixelFormat.
const PixelInfo PixelInfos[] = {{"BGRA", 4, 1, CAR_SRGB},
                                {" 8AG", 2, 1, CAR_GRAY},
                                {"WBGR", 8, 2, CAR_EXTENDED_SRGB},
                                {"61AG", 4, 2, CAR_EXTENDED_GRAY},
                                {"BGRA", 4, 1, CAR_DISPLAY_P3}};

struct FormatEntry {
  uint16_t attribute;
  bool always;
};

// The meaning of 26 and 27 is not known.
const FormatEntry MacFormat[] = {{CAR_APPEARANCE, true},
                                 {CAR_LOCALIZATION, true},
                                 {CAR_ELEMENT, true},
                                 {CAR_PART, true},
                                 {CAR_SIZE, true},
                                 {CAR_DIRECTION, false},
                                 {CAR_IDENTIFIER, true},
                                 {CAR_DIMENSION1, false},
                                 {CAR_DIMENSION2, false},
                                 {CAR_LAYER, true},
                                 {CAR_SCALE, true},
                                 {CAR_GAMUT, false},
                                 {CAR_TARGET, false},
                                 {26, false},
                                 {27, false}};

const FormatEntry MobileFormat[] = {{CAR_APPEARANCE, true},
                                    {CAR_LOCALIZATION, true},
                                    {CAR_SCALE, true},
                                    {CAR_IDIOM, true},
                                    {CAR_SUBTYPE, true},
                                    {26, false},
                                    {27, false},
                                    {CAR_DIMENSION2, false},
                                    {CAR_DIMENSION1, false},
                                    {CAR_TARGET, false},
                                    {CAR_GAMUT, false},
                                    {CAR_DIRECTION, false},
                                    {CAR_WIDTH_CLASS, false},
                                    {CAR_HEIGHT_CLASS, false},
                                    {CAR_GRAPHICS, false},
                                    {CAR_MEMORY, false},
                                    {CAR_IDENTIFIER, true},
                                    {CAR_ELEMENT, true},
                                    {CAR_PART, true}};

} // unnamed namespace

std::vector<uint16_t> getKeyFormat(bool mac, const std::set<uint16_t> &used) {
  std::vector<uint16_t> format;
  const auto add = [&](const FormatEntry &entry) {
    if (entry.always || used.count(entry.attribute))
      format.push_back(entry.attribute);
  };
  if (mac)
    std::for_each(std::begin(MacFormat), std::end(MacFormat), add);
  else
    std::for_each(std::begin(MobileFormat), std::end(MobileFormat), add);
  return format;
}

int getSubtypeBit(uint16_t subtype) {
  switch (subtype) {
  case 568: // retina4
    return 1;
  case 569: // 667h
    return 2;
  case 570: // 736h
    return 3;
  case 2732: // 1366h
    return 4;
  case 2436: // 2436h
    return 11;
  case 2688: // 2688h
    return 12;
  case 1792: // 1792h, and the large size of phone icons
    return 16;
  case 32401: // mac-catalyst
    return 17;
  default:
    return -1;
  }
}

bool getMask(uint16_t attribute, const std::set<uint16_t> &values,
             uint32_t &mask) {
  if (attribute == CAR_APPEARANCE || attribute == CAR_ELEMENT ||
      attribute == CAR_PART || attribute == CAR_IDENTIFIER) {
    mask = 0xffffffff;
    return true;
  }
  mask = 0;
  for (uint16_t value : values) {
    // The bit says whether there is a locale, not which one.
    if (attribute == CAR_LOCALIZATION) {
      mask |= value ? 2 : 1;
      continue;
    }
    const int subtype = attribute == CAR_SUBTYPE ? getSubtypeBit(value) : -1;
    const unsigned bit = subtype < 0 ? value : static_cast<unsigned>(subtype);
    if (bit > 31)
      return false;
    mask |= uint32_t(1) << bit;
  }
  return true;
}

bool isValidText(const std::string &text, size_t maxSize) {
  return text.size() <= maxSize && text.find('\0') == std::string::npos &&
         util::isUTF8(text);
}

bool isAscii(const std::string &text) {
  return std::all_of(text.begin(), text.end(), [](char c) {
    return static_cast<unsigned char>(c) < 0x80;
  });
}

const PixelInfo &getPixelInfo(CarPixelFormat format) {
  return PixelInfos[format];
}

const PixelInfo *findPixelInfo(const uint8_t *tag) {
  for (const PixelInfo &info : PixelInfos)
    if (!std::memcmp(info.tag, tag, 4))
      return &info;
  return nullptr;
}

bool isValidSize(const PixelInfo &info, uint32_t width, uint32_t height) {
  const uint64_t count = uint64_t(width) * height;
  return width <= MaxCarDimension && height <= MaxCarDimension &&
         count <= MaxCarPixels && count * info.size <= MaxCarBitmapSize;
}

bool isOpaque(const PixelInfo &info, const util::Bytes &pixels) {
  static const uint8_t Full8[] = {0xff};
  static const uint8_t FullHalf[] = {0x00, 0x3c}; // 1.0
  const uint8_t *full = info.alphaSize == 1 ? Full8 : FullHalf;
  for (size_t at = info.size; at <= pixels.size(); at += info.size)
    if (std::memcmp(&pixels[at - info.alphaSize], full, info.alphaSize))
      return false;
  return true;
}

} // namespace car
} // namespace image
