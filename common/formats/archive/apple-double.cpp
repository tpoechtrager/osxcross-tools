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
// com.apple.* names are shorter; XATTR_MAXNAMELEN of macOS.
const size_t MaxNameLength = 127;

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


const char QuarantineName[] = "com.apple.quarantine";
const uint8_t QuarantinePrefix[] = {'q', '/'};

bool hasPrefix(const std::vector<uint8_t> &data) {
  return data.size() >= sizeof(QuarantinePrefix) &&
         std::equal(QuarantinePrefix,
                    QuarantinePrefix + sizeof(QuarantinePrefix), data.begin());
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

bool writeAppleDouble(const std::vector<platform::Attribute> &attributes,
                      std::vector<uint8_t> &data, std::string &error) {
  const platform::Attribute *finder = nullptr, *fork = nullptr;
  std::vector<const platform::Attribute *> others;
  uint64_t total = 0;

  for (const platform::Attribute &attribute : attributes) {
    total += attribute.data.size();

    if (attribute.name == "com.apple.FinderInfo") {
      finder = &attribute;
    } else if (attribute.name == "com.apple.ResourceFork") {
      fork = &attribute;
    } else if (attribute.name.size() > MaxNameLength) {
      error = "the name of the attribute " + attribute.name +
              " has more than 127 bytes";
      return false;
    } else {
      others.push_back(&attribute);
    }
  }

  if (finder && finder->data.size() != FinderInfoSize) {
    error = "com.apple.FinderInfo does not have 32 bytes";
    return false;
  }

  // Offsets are 32-bit; the headers take less than the margin.
  if (total >= UINT32_MAX - (1u << 24) || others.size() > UINT16_MAX) {
    error = "the attributes are too large";
    return false;
  }

  const size_t finderOffset = HeaderSize + 2 * EntrySize;
  const size_t header = finderOffset + AttributeHeader;
  size_t dataStart = header + AttributeHeaderSize;

  for (const platform::Attribute *attribute : others)
    dataStart += static_cast<size_t>(util::alignUp(
        AttributeSize + attribute->name.size() + 1, 4));

  size_t dataLength = 0;

  for (const platform::Attribute *attribute : others)
    dataLength += attribute->data.size();

  const size_t end = dataStart + dataLength;
  util::Bytes out;
  util::appendBE32(out, Magic);
  util::appendBE32(out, Version);
  util::append(out, std::string("Mac OS X        "));
  util::appendBE16(out, 2);
  util::appendBE32(out, FinderInfoEntry);
  util::appendBE32(out, static_cast<uint32_t>(finderOffset));
  util::appendBE32(out, static_cast<uint32_t>(end - finderOffset));
  util::appendBE32(out, ResourceForkEntry);
  util::appendBE32(out, static_cast<uint32_t>(end));
  util::appendBE32(out, static_cast<uint32_t>(fork ? fork->data.size() : 0));

  if (finder)
    util::append(out, finder->data);

  out.resize(header);
  util::append(out, std::string("ATTR"));
  util::appendBE32(out, 0); // a tag for debugging
  util::appendBE32(out, static_cast<uint32_t>(end));
  util::appendBE32(out, static_cast<uint32_t>(dataStart));
  util::appendBE32(out, static_cast<uint32_t>(dataLength));
  out.resize(out.size() + 12); // reserved
  util::appendBE16(out, 0);    // flags
  util::appendBE16(out, static_cast<uint16_t>(others.size()));
  size_t offset = dataStart;

  for (const platform::Attribute *attribute : others) {
    const size_t size = attribute->data.size();
    util::appendBE32(out, static_cast<uint32_t>(size ? offset : 0));
    util::appendBE32(out, static_cast<uint32_t>(size));
    util::appendBE16(out, 0);
    out.push_back(static_cast<uint8_t>(attribute->name.size() + 1));
    util::append(out, attribute->name);
    out.push_back(0);
    out.resize(static_cast<size_t>(util::alignUp(out.size(), 4)));
    offset += size;
  }

  for (const platform::Attribute *attribute : others)
    util::append(out, attribute->data);

  if (fork)
    util::append(out, fork->data);

  data.swap(out);
  return true;
}

void encodeQuarantine(std::vector<platform::Attribute> &attributes) {
  for (platform::Attribute &attribute : attributes) {
    if (attribute.name != QuarantineName || hasPrefix(attribute.data))
      continue;

    attribute.data.insert(attribute.data.begin(), QuarantinePrefix,
                          QuarantinePrefix + sizeof(QuarantinePrefix));
    attribute.data.push_back(0);
  }
}

void decodeQuarantine(std::vector<platform::Attribute> &attributes) {
  for (platform::Attribute &attribute : attributes) {
    if (attribute.name != QuarantineName || !hasPrefix(attribute.data))
      continue;

    attribute.data.erase(attribute.data.begin(),
                         attribute.data.begin() + sizeof(QuarantinePrefix));

    while (!attribute.data.empty() && attribute.data.back() == 0)
      attribute.data.pop_back();
  }
}

} // namespace archive
