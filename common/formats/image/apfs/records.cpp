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

#include "common/formats/image/apfs/records.h"

#include <cstring>

#include "common/base/util/bytes.h"

namespace image {
namespace apfs {

namespace {

const size_t RecordKeySize = 8;
const size_t NameValueSize = 18;
const size_t InodeValueSize = 92;
const size_t StreamSize = 40;
const uint32_t NameTypeMask = 0x000f;

enum InodeField { FIELD_PREVIOUS_SIZE = 5, FIELD_STREAM = 8 };

enum AttributeFlag { ATTRIBUTE_STREAM = 0x1, ATTRIBUTE_EMBEDDED = 0x2 };

bool fail(std::string &error, const char *reason) {
  error = reason;
  return false;
}

// Whether 'size' bytes are a text with one NUL, at the end.
bool isTerminated(const uint8_t *text, size_t size) {
  return size != 0 && memchr(text, 0, size) == text + size - 1;
}

// The extended fields of an inode or a directory entry: a header with their
// number and the size of their data, a description of 4 bytes for each and
// the data, each padded to 8 bytes. Calls visit(type, data, size) for every
// field.
template <typename Visit>
bool readFields(const uint8_t *fields, size_t size, Visit visit) {
  if (size == 0)
    return true;

  if (size < 4)
    return false;

  const size_t count = util::readLE16(fields);
  const size_t used = util::readLE16(fields + 2);

  if (count > (size - 4) / 4)
    return false;

  const uint8_t *data = fields + 4 + count * 4;
  size_t rest = size - 4 - count * 4;

  if (used > rest)
    return false;

  for (size_t i = 0; i < count; i++) {
    const uint8_t *description = fields + 4 + i * 4;
    const size_t length = util::readLE16(description + 2);
    const size_t padded = (length + 7) / 8 * 8;

    if (padded > rest)
      return false;

    if (!visit(description[0], data, length))
      return false;

    data += padded;
    rest -= padded;
  }

  return true;
}

} // unnamed namespace

bool parseName(const uint8_t *key, size_t keySize, const uint8_t *value,
               size_t valueSize, bool hashed, NameRecord &record,
               std::string &error) {
  // The length includes the NUL. With a hash it has the lower 10 bits of a
  // word.
  const size_t start = RecordKeySize + (hashed ? 4 : 2);

  if (keySize < start)
    return fail(error, "a directory entry is too short");

  const size_t length = hashed ? util::readLE32(key + RecordKeySize) & 0x3ff
                               : util::readLE16(key + RecordKeySize);

  if (length != keySize - start)
    return fail(error, "wrong length of a name");

  const uint8_t *name = key + start;

  if (!isTerminated(name, length))
    return fail(error, "a name without a NUL at its end, or with another one");

  record.name = reinterpret_cast<const char *>(name);
  record.nameSize = length - 1;

  if (record.nameSize == 0 || strcmp(record.name, ".") == 0 ||
      strcmp(record.name, "..") == 0 ||
      memchr(name, '/', record.nameSize) != nullptr)
    return fail(error, "an empty name, '.', '..' or a name with a '/'");

  if (valueSize < NameValueSize ||
      !readFields(value + NameValueSize, valueSize - NameValueSize,
                  [](uint8_t, const uint8_t *, size_t) { return true; }))
    return fail(error, "a directory entry has the wrong size");

  record.inode = util::readLE64(value);
  record.type = util::readLE16(value + 16) & NameTypeMask;
  return true;
}

bool parseInode(const uint8_t *key, size_t keySize, const uint8_t *value,
                size_t valueSize, InodeRecord &record, std::string &error) {
  (void)key;

  if (keySize != RecordKeySize || valueSize < InodeValueSize)
    return fail(error, "its inode has the wrong size");

  record.parent = util::readLE64(value);
  record.stream = util::readLE64(value + 8);
  record.modified = static_cast<int64_t>(util::readLE64(value + 24));
  record.flags = util::readLE64(value + 48);
  record.links = static_cast<int32_t>(util::readLE32(value + 56));
  record.bsdFlags = util::readLE32(value + 68);
  record.owner = util::readLE32(value + 72);
  record.group = util::readLE32(value + 76);
  record.mode = util::readLE16(value + 80);
  record.uncompressedSize = util::readLE64(value + 84);
  record.hasStream = false;
  record.streamSize = 0;
  record.hasPreviousSize = false;

  const auto visit = [&](uint8_t type, const uint8_t *data, size_t size) {
    if (type == FIELD_PREVIOUS_SIZE)
      record.hasPreviousSize = true;

    if (type != FIELD_STREAM)
      return true;

    if (record.hasStream || size != StreamSize)
      return false;

    record.hasStream = true;
    record.streamSize = util::readLE64(data);
    return true;
  };

  if (!readFields(value + InodeValueSize, valueSize - InodeValueSize, visit))
    return fail(error, "its inode has damaged extended fields");

  return true;
}

bool parseAttribute(const uint8_t *key, size_t keySize, const uint8_t *value,
                    size_t valueSize, AttributeRecord &record,
                    std::string &error) {
  const size_t start = RecordKeySize + 2;

  if (keySize < start ||
      util::readLE16(key + RecordKeySize) != keySize - start ||
      !isTerminated(key + start, keySize - start))
    return fail(error, "damaged name of an attribute");

  record.name = reinterpret_cast<const char *>(key + start);
  record.nameSize = keySize - start - 1;

  if (valueSize < 4 || util::readLE16(value + 2) != valueSize - 4)
    return fail(error, "an attribute has the wrong size");

  const uint32_t flags = util::readLE16(value);
  record.isStream = (flags & ATTRIBUTE_STREAM) != 0;

  if (record.isStream == ((flags & ATTRIBUTE_EMBEDDED) != 0))
    return fail(error, "an attribute that is neither a data stream nor "
                       "embedded, or both");

  record.data = value + 4;
  record.size = valueSize - 4;
  record.stream = 0;

  if (record.isStream) {
    if (record.size != 8 + StreamSize)
      return fail(error, "an attribute has a damaged data stream");

    record.stream = util::readLE64(record.data);
    record.size = util::readLE64(record.data + 8);
    record.data = nullptr;
  }

  return true;
}

} // namespace apfs
} // namespace image
