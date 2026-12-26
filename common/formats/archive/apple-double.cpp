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


#include "common/formats/archive/apple-double.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/bytes.h"

namespace archive {

namespace {

const uint32_t Magic = 0x00051607;
const uint32_t Version = 0x00020000;
const uint32_t ResourceForkEntry = 2;
const uint32_t FinderInfoEntry = 9;
const size_t HeaderSize = 26;
const size_t EntrySize = 12;
const size_t FinderInfoSize = 32;
// Two bytes of padding follow the Finder information, then the header of the
// attributes: "ATTR", a tag, three sizes and offsets, 12 reserved bytes,
// flags and the number of attributes.
const size_t AttributeHeader = FinderInfoSize + 2;
const size_t AttributeHeaderSize = 36;
// An attribute: offset, length, flags and the length of the name, which
// follows with its NUL. The next one starts at a multiple of 4.
const size_t AttributeSize = 11;

bool isInside(const std::vector<uint8_t> &data, uint64_t offset,
              uint64_t length) {
  return offset <= data.size() && length <= data.size() - offset;
}

// Collects the attributes. Their headers and values together cannot be larger
// than the file. Without this check, many attributes that point to the same
// bytes would take far more memory than the file.
class Collector {
public:
  Collector(size_t fileSize, std::vector<platform::Attribute> &attributes)
      : left(fileSize), attributes(attributes) {}

  // 'headerSize' is that of the entry or attribute that describes the value.
  bool add(const std::string &name, size_t headerSize, const uint8_t *data,
           size_t size) {
    if (headerSize > left || size > left - headerSize)
      return false;

    left -= headerSize + size;
    platform::Attribute attribute;
    attribute.name = name;
    attribute.data.assign(data, data + size);
    attributes.push_back(attribute);
    return true;
  }

private:
  size_t left;
  std::vector<platform::Attribute> &attributes;
};

// The attributes of the header at 'header', whose offsets count from the
// start of the file.
bool parseAttributes(const std::vector<uint8_t> &data, size_t header,
                     Collector &collector) {
  const unsigned count = util::readBE16(data.data() + header + 34);
  size_t pos = header + AttributeHeaderSize;

  for (unsigned i = 0; i < count; ++i) {
    if (!isInside(data, pos, AttributeSize))
      return false;

    const uint32_t offset = util::readBE32(data.data() + pos);
    const uint32_t length = util::readBE32(data.data() + pos + 4);
    const size_t nameLength = data[pos + 10];

    if (nameLength < 2 || !isInside(data, pos + AttributeSize, nameLength) ||
        data[pos + AttributeSize + nameLength - 1] != 0 ||
        !isInside(data, offset, length))
      return false;

    if (!collector.add(
            std::string(reinterpret_cast<const char *>(data.data()) + pos +
                        AttributeSize),
            AttributeSize + nameLength, data.data() + offset, length))
      return false;

    pos = (pos + AttributeSize + nameLength + 3) & ~static_cast<size_t>(3);
  }

  return true;
}

} // unnamed namespace

bool parseAppleDouble(const std::vector<uint8_t> &data,
                      std::vector<platform::Attribute> &attributes) {
  attributes.clear();

  if (data.size() < HeaderSize || util::readBE32(data.data()) != Magic ||
      util::readBE32(data.data() + 4) != Version)
    return false;

  Collector collector(data.size(), attributes);
  const unsigned count = util::readBE16(data.data() + 24);

  if (!isInside(data, HeaderSize, count * EntrySize))
    return false;

  for (unsigned i = 0; i < count; ++i) {
    const uint8_t *entry = data.data() + HeaderSize + i * EntrySize;
    const uint32_t id = util::readBE32(entry);
    const uint32_t offset = util::readBE32(entry + 4);
    const uint32_t length = util::readBE32(entry + 8);

    if (!isInside(data, offset, length))
      return false;

    if (id == ResourceForkEntry && length > 0 &&
        !collector.add("com.apple.ResourceFork", EntrySize,
                       data.data() + offset, length))
      return false;

    if (id != FinderInfoEntry || length < FinderInfoSize)
      continue;

    const uint8_t *finder = data.data() + offset;

    if (std::any_of(finder, finder + FinderInfoSize,
                    [](uint8_t byte) { return byte != 0; }) &&
        !collector.add("com.apple.FinderInfo", EntrySize, finder,
                       FinderInfoSize))
      return false;

    const size_t header = offset + AttributeHeader;

    if (length >= AttributeHeader + AttributeHeaderSize &&
        !memcmp(data.data() + header, "ATTR", 4) &&
        !parseAttributes(data, header, collector))
      return false;
  }

  return true;
}

} // namespace archive
