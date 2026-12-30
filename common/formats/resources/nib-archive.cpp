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

#include "common/formats/resources/nib-archive.h"

#include <cfloat>
#include <cmath>
#include <cstring>

namespace resources {

namespace {

const char Magic[] = "NIBArchive";
const size_t MagicSize = 10;
const size_t HeaderSize = MagicSize + 10 * 4;
const uint32_t Version = 1;
const uint32_t CoderVersion = 10;
const uint8_t UIKitTrailer[4] = {'L', 'N', 'E', 0};

// The smallest size of an entry of each section.
const size_t MinObjectSize = 3;
const size_t MinKeySize = 1;
const size_t MinValueSize = 2;
const size_t MinClassSize = 3;

// The size of the payload of the types with a fixed one.
size_t getPayloadSize(NibArchive::Type type) {
  switch (type) {
  case NibArchive::INT8:
    return 1;
  case NibArchive::INT16:
    return 2;
  case NibArchive::INT32:
  case NibArchive::FLOAT:
  case NibArchive::OBJECT:
    return 4;
  case NibArchive::INT64:
  case NibArchive::DOUBLE:
    return 8;
  default:
    return 0;
  }
}

struct Input {
  const util::Bytes &data;
  size_t at;

  size_t getLeft() const { return data.size() - at; }

  // Fails for a number that does not fit 32 bits or has a needless byte.
  bool readNumber(uint32_t &value) {
    uint64_t result = 0;
    for (int shift = 0; shift < 35 && at < data.size(); shift += 7) {
      const uint8_t byte = data[at++];
      result |= static_cast<uint64_t>(byte & 0x7f) << shift;
      if (byte & 0x80) {
        if (result > 0xffffffff || (shift && !(byte & 0x7f)))
          return false;
        value = static_cast<uint32_t>(result);
        return true;
      }
    }
    return false;
  }

  bool readBytes(size_t size, util::Bytes &bytes) {
    if (size > getLeft())
      return false;
    bytes.assign(data.begin() + at, data.begin() + at + size);
    at += size;
    return true;
  }

  bool readString(size_t size, std::string &text) {
    if (size > getLeft())
      return false;
    text.assign(data.begin() + at, data.begin() + at + size);
    at += size;
    return true;
  }

  // 'size' is 1 to 8.
  bool readInteger(size_t size, uint64_t &value) {
    if (size > getLeft())
      return false;
    value = 0;
    for (size_t i = 0; i < size; ++i)
      value |= static_cast<uint64_t>(data[at++]) << (8 * i);
    return true;
  }
};

bool parseValue(Input &input, NibArchive::Value &value, std::string &error) {
  if (!input.readNumber(value.key) || !input.getLeft()) {
    error = "damaged value";
    return false;
  }

  const uint8_t type = input.data[input.at++];
  if (type > NibArchive::OBJECT) {
    error = "unknown value type";
    return false;
  }
  value.type = static_cast<NibArchive::Type>(type);

  if (value.type == NibArchive::DATA) {
    uint32_t size = 0;
    if (!input.readNumber(size) || !input.readBytes(size, value.data)) {
      error = "damaged data value";
      return false;
    }
    return true;
  }

  const size_t size = getPayloadSize(value.type);
  uint64_t bits = 0;
  if (size && !input.readInteger(size, bits)) {
    error = "value beyond the end";
    return false;
  }

  switch (value.type) {
  case NibArchive::INT8:
    value.integer = static_cast<int8_t>(bits);
    break;
  case NibArchive::INT16:
    value.integer = static_cast<int16_t>(bits);
    break;
  case NibArchive::INT32:
    value.integer = static_cast<int32_t>(bits);
    break;
  case NibArchive::INT64:
    value.integer = static_cast<int64_t>(bits);
    break;
  case NibArchive::OBJECT:
    value.integer = static_cast<int64_t>(bits);
    break;
  case NibArchive::FLOAT: {
    const uint32_t word = static_cast<uint32_t>(bits);
    // A signaling NaN changes when it is widened to a double.
    if ((word & 0x7fc00000) == 0x7f800000 && (word & 0x003fffff)) {
      error = "float that cannot be kept";
      return false;
    }
    float number;
    std::memcpy(&number, &word, sizeof(number));
    value.number = number;
    break;
  }
  case NibArchive::DOUBLE:
    std::memcpy(&value.number, &bits, sizeof(value.number));
    break;
  default:
    break;
  }

  return true;
}

void appendNumber(util::Bytes &bytes, uint32_t value) {
  while (value > 0x7f) {
    bytes.push_back(value & 0x7f);
    value >>= 7;
  }
  bytes.push_back(static_cast<uint8_t>(value | 0x80));
}

void appendInteger(util::Bytes &bytes, uint64_t value, size_t size) {
  for (size_t i = 0; i < size; ++i)
    bytes.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

bool fits(int64_t value, NibArchive::Type type) {
  switch (type) {
  case NibArchive::INT8:
    return value >= INT8_MIN && value <= INT8_MAX;
  case NibArchive::INT16:
    return value >= INT16_MIN && value <= INT16_MAX;
  case NibArchive::INT32:
    return value >= INT32_MIN && value <= INT32_MAX;
  default:
    return true;
  }
}

bool isTrailer(const util::Bytes &trailer) {
  return trailer.empty() ||
         (trailer.size() == sizeof(UIKitTrailer) &&
          !std::memcmp(trailer.data(), UIKitTrailer, sizeof(UIKitTrailer)));
}

bool writeValue(const NibArchive &archive, const NibArchive::Value &value,
                util::Bytes &bytes, std::string &error) {
  if (value.key >= archive.keys.size()) {
    error = "key index out of range";
    return false;
  }
  if (value.type < NibArchive::INT8 || value.type > NibArchive::OBJECT) {
    error = "unknown value type";
    return false;
  }

  appendNumber(bytes, value.key);
  bytes.push_back(static_cast<uint8_t>(value.type));

  uint64_t bits = 0;
  switch (value.type) {
  case NibArchive::INT8:
  case NibArchive::INT16:
  case NibArchive::INT32:
  case NibArchive::INT64:
    if (!fits(value.integer, value.type)) {
      error = "integer does not fit its type";
      return false;
    }
    bits = static_cast<uint64_t>(value.integer);
    break;
  case NibArchive::OBJECT:
    if (value.integer < 0 ||
        static_cast<uint64_t>(value.integer) >= archive.objects.size()) {
      error = "object index out of range";
      return false;
    }
    bits = static_cast<uint64_t>(value.integer);
    break;
  case NibArchive::FLOAT: {
    if (std::isfinite(value.number) && std::fabs(value.number) > FLT_MAX) {
      error = "number too large for a float";
      return false;
    }
    const float number = static_cast<float>(value.number);
    uint32_t word;
    std::memcpy(&word, &number, sizeof(word));
    bits = word;
    break;
  }
  case NibArchive::DOUBLE:
    std::memcpy(&bits, &value.number, sizeof(bits));
    break;
  case NibArchive::DATA:
    if (value.data.size() > UINT32_MAX) {
      error = "data too long";
      return false;
    }
    appendNumber(bytes, static_cast<uint32_t>(value.data.size()));
    util::append(bytes, value.data);
    return true;
  default:
    break;
  }

  appendInteger(bytes, bits, getPayloadSize(value.type));
  return true;
}

} // unnamed namespace

bool parseNibArchive(const util::Bytes &data, NibArchive &archive,
                     std::string &error, size_t maxEntries) {
  archive = NibArchive();

  if (data.size() < HeaderSize ||
      std::memcmp(data.data(), Magic, MagicSize)) {
    error = "not a NIB archive";
    return false;
  }

  uint32_t header[10];
  for (size_t i = 0; i < 10; ++i)
    header[i] = util::readLE32(data.data() + MagicSize + 4 * i);

  if (header[0] != Version || header[1] != CoderVersion) {
    error = "unknown version of the NIB archive";
    return false;
  }

  // Before anything is allocated: the sections follow each other, each can
  // hold its entries up to the next one, and all entries stay below the limit.
  const char *const sectionNames[4] = {"objects", "keys", "values", "classes"};
  const size_t minSizes[4] = {MinObjectSize, MinKeySize, MinValueSize,
                              MinClassSize};
  size_t entries = 0;
  for (size_t i = 0; i < 4; ++i) {
    const uint32_t count = header[2 + 2 * i];
    const uint32_t offset = header[3 + 2 * i];
    const size_t end = i < 3 ? header[5 + 2 * i] : data.size();
    if ((!i && offset != HeaderSize) || end < offset || end > data.size() ||
        count > (end - offset) / minSizes[i]) {
      error = std::string("wrong count or offset of the ") + sectionNames[i];
      return false;
    }
    if (count > maxEntries - entries) {
      error = "too many entries in the NIB archive";
      return false;
    }
    entries += count;
  }

  Input input = {data, HeaderSize};

  // Whether the section begins where the one before it ends.
  const auto begin = [&](int index) { return header[index + 1] == input.at; };

  if (!begin(2)) {
    error = "wrong count or offset of the objects";
    return false;
  }

  struct Range {
    uint32_t first;
    uint32_t count;
  };
  std::vector<Range> ranges(header[2]);
  archive.objects.resize(header[2]);

  for (size_t i = 0; i < ranges.size(); ++i) {
    if (!input.readNumber(archive.objects[i].classIndex) ||
        !input.readNumber(ranges[i].first) ||
        !input.readNumber(ranges[i].count)) {
      error = "damaged object";
      return false;
    }
    if (archive.objects[i].classIndex >= header[8]) {
      error = "class index out of range";
      return false;
    }
  }

  if (!begin(4)) {
    error = "wrong count or offset of the keys";
    return false;
  }

  archive.keys.resize(header[4]);
  for (std::string &key : archive.keys) {
    uint32_t size = 0;
    if (!input.readNumber(size) || !input.readString(size, key)) {
      error = "damaged key";
      return false;
    }
  }

  if (!begin(6)) {
    error = "wrong count or offset of the values";
    return false;
  }

  uint32_t next = 0;
  for (size_t i = 0; i < ranges.size(); ++i) {
    const Range &range = ranges[i];
    if (range.first != (range.count ? next : 0) ||
        range.count > header[6] - next) {
      error = "values out of the order of the objects";
      return false;
    }
    next += range.count;

    archive.objects[i].values.resize(range.count);
    for (NibArchive::Value &value : archive.objects[i].values) {
      if (!parseValue(input, value, error))
        return false;
      if (value.key >= header[4]) {
        error = "key index out of range";
        return false;
      }
      if (value.type == NibArchive::OBJECT && value.integer >= header[2]) {
        error = "object index out of range";
        return false;
      }
    }
  }

  if (next != header[6]) {
    error = "values that belong to no object";
    return false;
  }

  if (!begin(8)) {
    error = "wrong count or offset of the classes";
    return false;
  }

  archive.classes.resize(header[8]);
  for (NibArchive::Class &entry : archive.classes) {
    uint32_t size = 0, count = 0;
    if (!input.readNumber(size) || !input.readNumber(count) ||
        count > input.getLeft() / 4) {
      error = "damaged class";
      return false;
    }

    entry.fallbacks.resize(count);
    for (uint32_t &fallback : entry.fallbacks) {
      uint64_t index = 0;
      if (!input.readInteger(4, index) || index >= header[8]) {
        error = "fallback class out of range";
        return false;
      }
      fallback = static_cast<uint32_t>(index);
    }

    if (!size || !input.readString(size, entry.name) ||
        entry.name.find('\0') != entry.name.size() - 1) {
      error = "damaged class name";
      return false;
    }
    entry.name.resize(entry.name.size() - 1);
  }

  if (!input.readBytes(input.getLeft(), archive.trailer) ||
      !isTrailer(archive.trailer)) {
    error = "unknown data after the classes";
    return false;
  }

  return true;
}

bool writeNibArchive(const NibArchive &archive, util::Bytes &data,
                     std::string &error) {
  data.clear();

  if (!isTrailer(archive.trailer)) {
    error = "unknown trailer";
    return false;
  }

  util::Bytes objects, keys, values, classes;
  size_t valueCount = 0;

  for (const NibArchive::Object &object : archive.objects) {
    if (object.classIndex >= archive.classes.size()) {
      error = "class index out of range";
      return false;
    }
    if (object.values.size() > UINT32_MAX - valueCount) {
      error = "too many values";
      return false;
    }

    appendNumber(objects, object.classIndex);
    appendNumber(objects, object.values.empty()
                              ? 0
                              : static_cast<uint32_t>(valueCount));
    appendNumber(objects, static_cast<uint32_t>(object.values.size()));
    valueCount += object.values.size();

    for (const NibArchive::Value &value : object.values)
      if (!writeValue(archive, value, values, error))
        return false;
  }

  for (const std::string &key : archive.keys) {
    if (key.size() > UINT32_MAX) {
      error = "key too long";
      return false;
    }
    appendNumber(keys, static_cast<uint32_t>(key.size()));
    util::append(keys, key);
  }

  for (const NibArchive::Class &entry : archive.classes) {
    if (entry.name.find('\0') != std::string::npos ||
        entry.name.size() >= UINT32_MAX ||
        entry.fallbacks.size() > UINT32_MAX) {
      error = "bad class name";
      return false;
    }
    appendNumber(classes, static_cast<uint32_t>(entry.name.size() + 1));
    appendNumber(classes, static_cast<uint32_t>(entry.fallbacks.size()));
    for (const uint32_t fallback : entry.fallbacks) {
      if (fallback >= archive.classes.size()) {
        error = "fallback class out of range";
        return false;
      }
      appendInteger(classes, fallback, 4);
    }
    util::append(classes, entry.name);
    classes.push_back(0);
  }

  const size_t counts[4] = {archive.objects.size(), archive.keys.size(),
                            valueCount, archive.classes.size()};
  const util::Bytes *const sections[4] = {&objects, &keys, &values, &classes};
  uint64_t offset = HeaderSize;
  uint32_t header[10] = {Version, CoderVersion};

  for (size_t i = 0; i < 4; ++i) {
    if (counts[i] > UINT32_MAX || offset > UINT32_MAX) {
      error = "archive too large";
      return false;
    }
    header[2 + 2 * i] = static_cast<uint32_t>(counts[i]);
    header[3 + 2 * i] = static_cast<uint32_t>(offset);
    offset += sections[i]->size();
  }

  data.assign(Magic, Magic + MagicSize);
  for (const uint32_t word : header)
    appendInteger(data, word, 4);
  for (const util::Bytes *section : sections)
    util::append(data, *section);
  util::append(data, archive.trailer);
  return true;
}

} // namespace resources
