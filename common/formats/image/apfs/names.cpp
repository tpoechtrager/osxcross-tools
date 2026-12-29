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

#include "common/formats/image/apfs/names.h"

#include <algorithm>

#include "common/base/util/bytes.h"
#include "common/base/util/text.h"
#include "common/formats/image/apfs/name-tables.h"

namespace image {
namespace apfs {

namespace {

// The Hangul syllables and the parts they are made of (Unicode 17, 3.12).
const uint32_t HangulFirst = 0xac00;
const uint32_t HangulCount = 11172;
const uint32_t LeadFirst = 0x1100;
const uint32_t VowelFirst = 0x1161;
const uint32_t TailBase = 0x11a7;
const uint32_t VowelTailCount = 21 * 28;
const uint32_t TailCount = 28;

const uint32_t HashMask = 0x3fffff;

// The code points of UTF-8 that util::isUTF8() accepts.
const ApfsMapping *findMapping(const ApfsMapping *table, size_t count,
                               uint32_t code) {
  const ApfsMapping *end = table + count;
  const ApfsMapping *found = std::lower_bound(
      table, end, code, [](const ApfsMapping &mapping, uint32_t c) {
        return mapping.code < c;
      });
  return found != end && found->code == code ? found : nullptr;
}

void appendDecomposed(uint32_t code, std::u32string &out) {
  if (code >= HangulFirst && code < HangulFirst + HangulCount) {
    const uint32_t index = code - HangulFirst;
    out += static_cast<char32_t>(LeadFirst + index / VowelTailCount);
    out += static_cast<char32_t>(VowelFirst +
                                 index % VowelTailCount / TailCount);

    if (index % TailCount != 0)
      out += static_cast<char32_t>(TailBase + index % TailCount);

    return;
  }

  const ApfsMapping *mapping =
      findMapping(ApfsDecompositions, ApfsDecompositionCount, code);

  if (!mapping) {
    out += static_cast<char32_t>(code);
    return;
  }

  for (unsigned i = 0; i < mapping->length; ++i)
    out += static_cast<char32_t>(ApfsDecompositionData[mapping->offset + i]);
}

unsigned getCombiningClass(uint32_t code) {
  const ApfsClassRange *end = ApfsClassRanges + ApfsClassRangeCount;
  const ApfsClassRange *found = std::lower_bound(
      ApfsClassRanges, end, code, [](const ApfsClassRange &range, uint32_t c) {
        return range.last < c;
      });
  return found != end && code >= found->first ? found->combiningClass : 0;
}

// Sorts each run of combining marks by their classes, keeping the order of
// marks of the same class.
void orderMarks(std::u32string &text) {
  for (size_t start = 0; start < text.size();) {
    if (getCombiningClass(text[start]) == 0) {
      ++start;
      continue;
    }

    size_t end = start + 1;

    while (end < text.size() && getCombiningClass(text[end]) != 0)
      ++end;

    std::stable_sort(text.begin() + start, text.begin() + end,
                     [](char32_t a, char32_t b) {
                       return getCombiningClass(a) < getCombiningClass(b);
                     });
    start = end;
  }
}

std::u32string decompose(const std::u32string &text) {
  std::u32string out;

  for (char32_t code : text)
    appendDecomposed(code, out);

  orderMarks(out);
  return out;
}

std::u32string foldCase(const std::u32string &text) {
  std::u32string out;

  for (char32_t code : text) {
    const ApfsMapping *mapping =
        findMapping(ApfsFoldings, ApfsFoldingCount, code);

    if (!mapping) {
      out += code;
      continue;
    }

    for (unsigned i = 0; i < mapping->length; ++i)
      out += static_cast<char32_t>(ApfsFoldingData[mapping->offset + i]);
  }

  return out;
}

bool isAssigned(uint32_t code) {
  const ApfsRange *end = ApfsAssignedRanges + ApfsAssignedRangeCount;
  const ApfsRange *found = std::lower_bound(
      ApfsAssignedRanges, end, code,
      [](const ApfsRange &range, uint32_t c) { return range.last < c; });
  return found != end && code >= found->first;
}

std::string formatCodePoint(uint32_t code) {
  std::string out;

  do {
    out.insert(out.begin(), "0123456789ABCDEF"[code & 15]);
    code >>= 4;
  } while (code != 0);

  return "U+" + std::string(out.size() < 4 ? 4 - out.size() : 0, '0') + out;
}

// Checks what all names need.
bool checkText(const std::string &name, std::string &error) {
  if (!util::isUTF8(name))
    error = "the name is not valid UTF-8";
  else if (name.find('\0') != std::string::npos)
    error = "the name contains a NUL";
  else
    return true;

  return false;
}

struct Crc32cTable {
  Crc32cTable() {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t value = i;

      for (int bit = 0; bit < 8; ++bit)
        value = (value >> 1) ^ ((value & 1) != 0 ? 0x82f63b78u : 0);

      entries[i] = value;
    }
  }

  uint32_t entries[256];
};

bool checkAssigned(const std::string &name, std::string &error) {
  for (char32_t code : decodeName(name)) {
    if (!isAssigned(code)) {
      error = "the name has " + formatCodePoint(code) +
              ", which Unicode 17 does not assign";
      return false;
    }
  }

  return true;
}

} // unnamed namespace

std::u32string decodeName(const std::string &text) {
  std::u32string out;

  for (size_t i = 0; i < text.size();) {
    const unsigned char first = static_cast<unsigned char>(text[i++]);
    uint32_t code = first;
    unsigned more = 0;

    if (first >= 0xf0) {
      code = first & 0x07;
      more = 3;
    } else if (first >= 0xe0) {
      code = first & 0x0f;
      more = 2;
    } else if (first >= 0xc0) {
      code = first & 0x1f;
      more = 1;
    }

    while (more-- != 0)
      code = code << 6 | (static_cast<unsigned char>(text[i++]) & 0x3f);

    out += static_cast<char32_t>(code);
  }

  return out;
}

bool checkName(const std::string &name, std::string &error) {
  if (!checkText(name, error))
    return false;

  if (name.empty() || name == "." || name == "..") {
    error = "the name is empty, \".\" or \"..\"";
    return false;
  }

  if (name.find('/') != std::string::npos) {
    error = "the name contains a '/'";
    return false;
  }

  if (!checkAssigned(name, error))
    return false;

  size_t units = 0;

  for (char32_t code : decodeName(name))
    units += code >= 0x10000 ? 2 : 1;

  if (units > MaxNameUnits) {
    error = "the name is longer than 255 UTF-16 units";
    return false;
  }

  return true;
}

// No check for unassigned code points: macOS 27 takes them in names of
// attributes.
bool checkAttributeName(const std::string &name, std::string &error) {
  if (!checkText(name, error))
    return false;

  if (name.empty()) {
    error = "the name is empty";
    return false;
  }

  if (name.size() > MaxAttributeNameBytes) {
    error = "the name is longer than 127 bytes";
    return false;
  }

  return true;
}

bool checkVolumeName(const std::string &name, std::string &error) {
  if (!checkText(name, error) || !checkAssigned(name, error))
    return false;

  if (name.size() > MaxVolumeNameBytes) {
    error = "the name is longer than 255 bytes";
    return false;
  }

  return true;
}

std::u32string getNameKey(const std::string &name, bool caseSensitive) {
  std::u32string key = decompose(decodeName(name));

  if (!caseSensitive)
    key = decompose(foldCase(key));

  return key;
}

uint32_t getNameHash(const std::string &name, bool caseSensitive) {
  uint32_t crc = 0xffffffff;

  for (char32_t code : getNameKey(name, caseSensitive)) {
    uint8_t bytes[4];
    util::writeLE32(bytes, code);
    crc = updateCrc32c(crc, bytes, sizeof(bytes));
  }

  return crc & HashMask;
}

uint32_t updateCrc32c(uint32_t crc, const uint8_t *data, size_t size) {
  static const Crc32cTable Table;

  for (size_t i = 0; i < size; ++i)
    crc = (crc >> 8) ^ Table.entries[(crc ^ data[i]) & 0xff];

  return crc;
}

} // namespace apfs
} // namespace image
