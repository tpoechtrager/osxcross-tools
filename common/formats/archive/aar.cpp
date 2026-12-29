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

#include "common/formats/archive/aar.h"

#include <algorithm>
#include <cstring>
#include <limits>

#include "common/base/util/bytes.h"

namespace archive {

namespace {

// The fields that a record may have once; a bit for each.
enum FieldBit {
  HAS_TYPE = 1,
  HAS_PATH = 2,
  HAS_LINK = 4,
  HAS_UID = 8,
  HAS_GID = 16,
  HAS_MODE = 32,
  HAS_MTIME = 64,
  HAS_DATA = 128,
  HAS_CLUSTER = 256
};

bool isKey(const uint8_t *key, const char *prefix) {
  return memcmp(key, prefix, 3) == 0;
}

uint64_t readInteger(const uint8_t *p, size_t width) {
  uint64_t value = 0;

  for (size_t i = width; i > 0; i--)
    value = value << 8 | p[i - 1];

  return value;
}

} // unnamed namespace

AarReader::AarReader(AarHandler &handler)
    : handler(handler), state(HEADER), position(0), readData(false),
      recordFill(0), recordSize(0), dataLeft(0), skipBefore(0),
      skipAfter(0) {}

void AarReader::start(uint64_t offset) {
  state = HEADER;
  position = offset;
  recordFill = 0;
  recordSize = 0;
  dataLeft = 0;
  skipBefore = 0;
  skipAfter = 0;
  readData = false;
  current = AarEntry();
}

bool AarReader::fail(const std::string &text, std::string &error) {
  state = FAILED;
  error = text;
  return false;
}

bool AarReader::handlerFailed(std::string &error) {
  return fail("Apple Archive handler failed in the record at offset " +
                  std::to_string(current.headerOffset),
              error);
}

// The start of a record: the magic and the length.
bool AarReader::checkPrefix(const uint8_t *prefix, std::string &error) {
  if (memcmp(prefix, "AA01", 4) != 0)
    return fail("not an Apple Archive record at offset " +
                    std::to_string(current.headerOffset),
                error);

  recordSize = util::readLE16(prefix + 4);

  if (recordSize < PrefixSize)
    return fail("invalid length of an Apple Archive record at offset " +
                    std::to_string(current.headerOffset),
                error);

  return true;
}

// Reads the fields of a complete record into 'current'.
bool AarReader::parseRecord(const uint8_t *p, size_t size,
                            std::string &error) {
  const std::string where =
      " at offset " + std::to_string(current.headerOffset);
  unsigned seen = 0;
  size_t at = PrefixSize;

  while (at < size) {
    if (size - at < 4)
      return fail("a field is cut off in the record" + where, error);

    const uint8_t *key = p + at;
    const uint8_t kind = key[3];
    at += 4;
    uint64_t number = 0;
    size_t width = 0;
    size_t stringSize = 0;
    unsigned bit = 0;
    bool integer = false;

    switch (kind) {
    case '1':
    case '2':
    case '4':
    case '8':
      width = kind - '0';
      integer = true;
      break;
    // Checksums and hashes of 4 to 64 bytes.
    case 'F':
      width = 4;
      break;
    case 'G':
      width = 20;
      break;
    case 'H':
      width = 32;
      break;
    case 'I':
      width = 48;
      break;
    case 'J':
      width = 64;
      break;
    case 'S':
      width = 8;
      break;
    case 'P':
    case 'A':
      width = 2;
      break;
    case 'B':
      width = 4;
      break;
    case 'C':
      width = 8;
      break;
    case 'T':
      width = 12;
      break;
    default:
      return fail("unknown type of a field in the record" + where, error);
    }

    if (size - at < width)
      return fail("a field is cut off in the record" + where, error);

    const uint8_t *value = p + at;
    at += width;

    if (kind == 'P') {
      stringSize = static_cast<size_t>(readInteger(value, 2));

      if (size - at < stringSize)
        return fail("a string is cut off in the record" + where, error);

      value = p + at;
      at += stringSize;
    } else if (integer || kind == 'A' || kind == 'B' || kind == 'C') {
      number = readInteger(value, width);
    }

    if (kind == 'A' || kind == 'B' || kind == 'C') {
      // The blobs follow the record in the order of their fields. Only the
      // data is read; extended attributes (XAT), ACLs and others are not.
      if (isKey(key, "DAT")) {
        bit = HAS_DATA;
        current.hasData = true;
        current.size = number;
      } else {
        uint64_t &skip = current.hasData ? skipAfter : skipBefore;

        if (number > std::numeric_limits<uint64_t>::max() - skip)
          return fail("a blob is too large in the record" + where, error);

        skip += number;
      }
    } else if (kind == '1' && isKey(key, "TYP")) {
      bit = HAS_TYPE;
      current.type = static_cast<uint8_t>(number);
    } else if (kind == 'P' && isKey(key, "PAT")) {
      bit = HAS_PATH;
      current.path.assign(reinterpret_cast<const char *>(value), stringSize);
    } else if (kind == 'P' && isKey(key, "LNK")) {
      bit = HAS_LINK;
      current.link.assign(reinterpret_cast<const char *>(value), stringSize);
    } else if (integer && isKey(key, "UID")) {
      bit = HAS_UID;
      current.uid = static_cast<uint32_t>(number);

      if (number > 0xffffffffu)
        return fail("invalid user in the record" + where, error);
    } else if (integer && isKey(key, "GID")) {
      bit = HAS_GID;
      current.gid = static_cast<uint32_t>(number);

      if (number > 0xffffffffu)
        return fail("invalid group in the record" + where, error);
    } else if (integer && isKey(key, "MOD")) {
      bit = HAS_MODE;
      current.mode = static_cast<uint32_t>(number);

      if (number > 0xffffffffu)
        return fail("invalid mode in the record" + where, error);
    } else if (integer && isKey(key, "HLC")) {
      bit = HAS_CLUSTER;
      current.hasHardLinkCluster = true;
      current.hardLinkCluster = number;
    } else if ((kind == 'S' || kind == 'T') && isKey(key, "MTM")) {
      bit = HAS_MTIME;
      current.hasMtime = true;
      current.mtimeSeconds = static_cast<int64_t>(readInteger(value, 8));
      current.mtimeNanoseconds =
          kind == 'T' ? static_cast<uint32_t>(readInteger(value + 8, 4)) : 0;
    }

    if ((seen & bit) != 0)
      return fail("a field occurs twice in the record" + where, error);

    seen |= bit;
  }

  // The first record of an archive that "aa archive -d <dir>" writes is the
  // directory itself: type D and an empty path.
  if ((seen & HAS_TYPE) == 0 || (seen & HAS_PATH) == 0 ||
      (current.path.empty() && current.type != 'D'))
    return fail("a record without type or path" + where, error);

  // Without a DAT field, every blob counts as one that follows the data.
  if (!current.hasData) {
    skipAfter = skipBefore;
    skipBefore = 0;
  }

  // Offsets behind the record, such as dataOffset, must not wrap around.
  uint64_t end = current.headerOffset + size;

  for (uint64_t length : {skipBefore, current.size, skipAfter}) {
    if (length > std::numeric_limits<uint64_t>::max() - end)
      return fail("a blob is too large in the record" + where, error);

    end += length;
  }

  current.dataOffset = current.headerOffset + size + skipBefore;
  return true;
}

// The whole record is at 'record': reads it, reports the entry and gets
// ready for the data.
bool AarReader::finishRecord(const uint8_t *p, size_t size,
                             std::string &error) {
  skipBefore = skipAfter = 0;

  if (!parseRecord(p, size, error))
    return false;

  AarHandler::Action action = handler.entry(current);

  if (action == AarHandler::STOP) {
    state = STOPPED;
    return true;
  }

  readData = action == AarHandler::READ_DATA;
  dataLeft = current.size;

  if (skipBefore != 0) {
    state = SKIP_BEFORE;
    return true;
  }

  return startData(error);
}

bool AarReader::startData(std::string &error) {
  if (dataLeft != 0) {
    state = DATA;
    return true;
  }

  return endEntry(error);
}

bool AarReader::endEntry(std::string &error) {
  state = skipAfter != 0 ? SKIP_AFTER : HEADER;

  if (!handler.entryEnd(current))
    return handlerFailed(error);

  return true;
}

bool AarReader::feed(const uint8_t *data, size_t size, std::string &error) {
  for (;;) {
    switch (state) {
    case STOPPED:
      position += size;
      return true;

    case FAILED:
      error = "the Apple Archive reader has failed before";
      return false;

    case HEADER: {
      if (size == 0)
        return true;

      if (recordFill == 0) {
        current = AarEntry();
        current.headerOffset = position;

        // The whole record is in the input: parse it there, without a copy.
        if (size >= PrefixSize) {
          if (!checkPrefix(data, error))
            return false;

          if (size >= recordSize) {
            const uint8_t *whole = data;
            const size_t length = recordSize;
            position += length;
            data += length;
            size -= length;

            if (!finishRecord(whole, length, error))
              return false;

            break;
          }
        }
      }

      // The record is collected; its prefix says how long it is.
      const size_t want = recordFill < PrefixSize ? PrefixSize : recordSize;
      const size_t take = std::min(want - recordFill, size);
      record.resize(std::max(record.size(), recordFill + take));
      memcpy(record.data() + recordFill, data, take);
      recordFill += take;
      position += take;
      data += take;
      size -= take;

      if (recordFill == PrefixSize && !checkPrefix(record.data(), error))
        return false;

      if (recordFill < PrefixSize || recordFill < recordSize) {
        // Longer than the prefix: make room for the rest.
        if (recordFill >= PrefixSize)
          record.resize(std::max(record.size(), recordSize));

        break;
      }

      const size_t length = recordSize;
      recordFill = 0;

      if (!finishRecord(record.data(), length, error))
        return false;

      break;
    }

    case DATA: {
      if (size == 0)
        return true;

      const size_t take =
          static_cast<size_t>(std::min<uint64_t>(dataLeft, size));

      if (readData && !handler.data(current, data, take))
        return handlerFailed(error);

      position += take;
      data += take;
      size -= take;
      dataLeft -= take;

      if (dataLeft != 0)
        break;

      if (!endEntry(error))
        return false;

      break;
    }

    case SKIP_BEFORE:
    case SKIP_AFTER: {
      if (size == 0)
        return true;

      uint64_t &left = state == SKIP_BEFORE ? skipBefore : skipAfter;
      const size_t take = static_cast<size_t>(std::min<uint64_t>(left, size));

      position += take;
      data += take;
      size -= take;
      left -= take;

      if (left != 0)
        break;

      if (state == SKIP_AFTER)
        state = HEADER;
      else if (!startData(error))
        return false;

      break;
    }
    }
  }
}

bool AarReader::finish(std::string &error) {
  if (state == FAILED) {
    error = "the Apple Archive reader has failed before";
    return false;
  }

  if (state == HEADER && recordFill == 0)
    return true;

  if (state == STOPPED)
    return true;

  return fail(state == HEADER
                  ? "the Apple Archive stream ends inside a record"
                  : "the Apple Archive stream ends inside file data",
              error);
}

} // namespace archive
