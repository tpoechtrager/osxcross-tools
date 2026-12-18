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

#include "common/formats/archive/cpio.h"

#include <algorithm>
#include <cstring>

namespace archive {

namespace {

// 'count' digits at 'p' in base 8 or 16, nothing else; the value must fit.
bool parseDigits(const uint8_t *p, size_t count, unsigned base,
                 uint64_t &value) {
  uint64_t result = 0;

  for (size_t i = 0; i < count; i++) {
    unsigned digit;
    uint8_t c = p[i];

    if (c >= '0' && c <= '9')
      digit = c - '0';
    else if (base == 16 && c >= 'a' && c <= 'f')
      digit = c - 'a' + 10;
    else if (base == 16 && c >= 'A' && c <= 'F')
      digit = c - 'A' + 10;
    else
      return false;

    if (digit >= base)
      return false;

    result = result * base + digit;
  }

  value = result;
  return true;
}

} // unnamed namespace

CpioReader::CpioReader(CpioHandler &handler)
    : handler(handler), state(HEADER), format(ODC), position(0),
      readData(false), headerFill(0), headerSize(0), nameSize(0), dataLeft(0),
      paddingLeft(0) {}

void CpioReader::start(uint64_t offset) {
  state = HEADER;
  position = offset;
  headerFill = 0;
  headerSize = 0;
  nameSize = 0;
  dataLeft = 0;
  paddingLeft = 0;
  readData = false;
  name.clear();
  current.reset();
}

bool CpioReader::fail(const std::string &text, std::string &error) {
  state = FAILED;
  error = text;
  return false;
}

// The start of a header: the magic of one of the formats.
bool CpioReader::checkMagic(const uint8_t *magic, std::string &error) {
  if (memcmp(magic, "070707", 6) == 0) {
    format = ODC;
    headerSize = OdcHeaderSize;
    return true;
  }

  if (memcmp(magic, "070701", 6) == 0 || memcmp(magic, "070702", 6) == 0) {
    format = NEWC;
    headerSize = NewcHeaderSize;
    return true;
  }

  return fail("not a cpio header at offset " +
                  std::to_string(current.headerOffset),
              error);
}

// Reads the fields of a complete header; the magic was checked.
bool CpioReader::parseHeader(const uint8_t *p, std::string &error) {
  uint64_t fields[13];
  const std::string where =
      " at offset " + std::to_string(current.headerOffset);

  if (format == ODC) {
    // dev ino mode uid gid nlink rdev mtime namesize filesize
    static const size_t Widths[10] = {6, 6, 6, 6, 6, 6, 6, 11, 6, 11};
    size_t at = 6;

    for (size_t i = 0; i < 10; i++) {
      if (!parseDigits(p + at, Widths[i], 8, fields[i]))
        return fail("invalid cpio header" + where, error);

      at += Widths[i];
    }

    current.dev = fields[0];
    current.ino = fields[1];
    current.mode = static_cast<uint32_t>(fields[2]);
    current.uid = static_cast<uint32_t>(fields[3]);
    current.gid = static_cast<uint32_t>(fields[4]);
    current.nlink = static_cast<uint32_t>(fields[5]);
    current.rdev = fields[6];
    current.mtime = fields[7];
    nameSize = static_cast<size_t>(fields[8]);
    current.size = fields[9];
  } else {
    if (current.headerOffset % 4 != 0)
      return fail("misaligned cpio header" + where, error);

    // ino mode uid gid nlink mtime filesize devmajor devminor rdevmajor
    // rdevminor namesize check
    for (size_t i = 0; i < 13; i++) {
      if (!parseDigits(p + 6 + i * 8, 8, 16, fields[i]))
        return fail("invalid cpio header" + where, error);
    }

    current.ino = fields[0];
    current.mode = static_cast<uint32_t>(fields[1]);
    current.uid = static_cast<uint32_t>(fields[2]);
    current.gid = static_cast<uint32_t>(fields[3]);
    current.nlink = static_cast<uint32_t>(fields[4]);
    current.mtime = fields[5];
    current.size = fields[6];
    current.dev = fields[7] << 32 | fields[8];
    current.rdev = fields[9] << 32 | fields[10];
    nameSize = static_cast<size_t>(fields[11]);
  }

  if (nameSize == 0 || nameSize > MaxNameSize)
    return fail("invalid length of a cpio name" + where, error);

  return true;
}

// The whole name is in 'name', with its NUL. Gets ready for the data, and
// reports the entry.
bool CpioReader::finishName(std::string &error) {
  if (name[name.size() - 1] != '\0' ||
      memchr(name.data(), 0, name.size() - 1) != nullptr)
    return fail("invalid cpio name at offset " +
                    std::to_string(current.headerOffset),
                error);

  name.resize(name.size() - 1);
  current.name = name;
  paddingLeft = format == NEWC
                    ? static_cast<size_t>((4 - (headerSize + nameSize) % 4) % 4)
                    : 0;
  current.dataOffset = position + paddingLeft;

  if (current.name == "TRAILER!!!") {
    state = FINISHED;
    return true;
  }

  CpioHandler::Action action = handler.entry(current);

  if (action == CpioHandler::STOP) {
    state = STOPPED;
    return true;
  }

  readData = action == CpioHandler::READ_DATA;
  dataLeft = current.size;
  state = paddingLeft != 0 ? NAME_PADDING : DATA;
  return true;
}

bool CpioReader::feed(const uint8_t *data, size_t size, std::string &error) {
  for (;;) {
    switch (state) {
    case FINISHED:
    case STOPPED:
      position += size;
      return true;

    case FAILED:
      error = "the cpio reader has failed before";
      return false;

    case HEADER: {
      if (size == 0)
        return true;

      if (headerFill == 0) {
        current.reset();
        current.headerOffset = position;

        // The whole header is in the input: parse it there, without a copy.
        if (size >= NewcHeaderSize) {
          if (!checkMagic(data, error) || !parseHeader(data, error))
            return false;

          position += headerSize;
          data += headerSize;
          size -= headerSize;
          name.clear();
          state = NAME;
          break;
        }
      }

      // The header is collected; the magic says how long it is.
      size_t want = headerFill < 6 ? 6 : headerSize;
      size_t take = std::min(want - headerFill, size);
      memcpy(header + headerFill, data, take);
      headerFill += take;
      position += take;
      data += take;
      size -= take;

      if (headerFill == 6 && !checkMagic(header, error))
        return false;

      if (headerFill < 6 || headerFill < headerSize)
        break;

      if (!parseHeader(header, error))
        return false;

      headerFill = 0;
      name.clear();
      state = NAME;
      break;
    }

    case NAME: {
      if (size == 0)
        return true;

      size_t take = std::min(nameSize - name.size(), size);
      name.append(reinterpret_cast<const char *>(data), take);
      position += take;
      data += take;
      size -= take;

      if (name.size() == nameSize && !finishName(error))
        return false;

      break;
    }

    case NAME_PADDING:
    case DATA_PADDING: {
      if (paddingLeft != 0) {
        if (size == 0)
          return true;

        size_t take = std::min(paddingLeft, size);
        position += take;
        data += take;
        size -= take;
        paddingLeft -= take;
      }

      if (paddingLeft != 0)
        break;

      if (state == NAME_PADDING) {
        state = DATA;
        break;
      }

      if (!handler.entryEnd(current))
        return fail("cpio handler failed", error);

      state = HEADER;
      break;
    }

    case DATA: {
      if (dataLeft != 0) {
        if (size == 0)
          return true;

        size_t take = static_cast<size_t>(std::min<uint64_t>(dataLeft, size));

        if (readData && !handler.data(current, data, take))
          return fail("cpio handler failed", error);

        position += take;
        data += take;
        size -= take;
        dataLeft -= take;
      }

      if (dataLeft != 0)
        break;

      paddingLeft = format == NEWC
                        ? static_cast<size_t>((4 - current.size % 4) % 4)
                        : 0;
      state = DATA_PADDING;
      break;
    }
    }
  }
}

} // namespace archive
