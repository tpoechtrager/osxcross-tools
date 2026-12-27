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

#include "common/formats/image/hfs-names.h"

#include <algorithm>
#include <cstdint>

#include "common/base/platform/windows-path.h"
#include "common/base/util/text.h"
#include "common/formats/image/hfs-name-tables.h"

namespace image {

namespace {

// The Hangul syllables and the parts they are made of (Unicode 3.0, 3.11).
const char32_t HangulFirst = 0xac00;
const char32_t HangulCount = 11172;
const char32_t LeadFirst = 0x1100;
const char32_t VowelFirst = 0x1161;
const char32_t TailBase = 0x11a7;
const char32_t VowelTailCount = 21 * 28;
const char32_t TailCount = 28;

// Appends the canonical decomposition of 'code'.
void appendDecomposed(char32_t code, std::u32string &out) {
  if (code >= HangulFirst && code < HangulFirst + HangulCount) {
    const char32_t index = code - HangulFirst;
    out += LeadFirst + index / VowelTailCount;
    out += VowelFirst + index % VowelTailCount / TailCount;

    if (index % TailCount != 0)
      out += TailBase + index % TailCount;

    return;
  }

  const HfsDecomposition *end = HfsDecompositions + HfsDecompositionCount;
  const HfsDecomposition *found = std::lower_bound(
      HfsDecompositions, end, code,
      [](const HfsDecomposition &entry, char32_t c) { return entry.code < c; });

  if (found == end || found->code != code) {
    out += code;
    return;
  }

  for (unsigned i = 0; i < found->length; ++i)
    out += static_cast<char32_t>(HfsDecomposedUnits[found->offset + i]);
}

unsigned getCombiningClass(char32_t code) {
  const HfsClassRange *end = HfsClassRanges + HfsClassRangeCount;
  const HfsClassRange *found = std::lower_bound(
      HfsClassRanges, end, code,
      [](const HfsClassRange &range, char32_t c) { return range.last < c; });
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

// The code points of UTF-16 without unpaired surrogates.
std::u32string toCodePoints(const std::u16string &text) {
  std::u32string out;

  for (size_t i = 0; i < text.size(); ++i) {
    char32_t code = text[i];

    if (code >= 0xd800 && code < 0xdc00)
      code = 0x10000 + ((code - 0xd800) << 10) + (text[++i] - 0xdc00);

    out += code;
  }

  return out;
}

void appendUTF16(char32_t code, std::u16string &out) {
  if (code < 0x10000) {
    out += static_cast<char16_t>(code);
    return;
  }

  out += static_cast<char16_t>(0xd800 + ((code - 0x10000) >> 10));
  out += static_cast<char16_t>(0xdc00 + ((code - 0x10000) & 0x3ff));
}

bool isIgnored(char16_t unit) {
  return (unit >= 0x200c && unit <= 0x200f) ||
         (unit >= 0x202a && unit <= 0x202e) ||
         (unit >= 0x206a && unit <= 0x206f) || unit == 0xfeff;
}

char16_t fold(char16_t unit) {
  // NUL sorts after all other units.
  if (unit == 0)
    return 0xffff;

  const HfsFoldRange *end = HfsFoldRanges + HfsFoldRangeCount;
  const HfsFoldRange *found = std::lower_bound(
      HfsFoldRanges, end, unit,
      [](const HfsFoldRange &range, char16_t c) { return range.last < c; });

  if (found == end || unit < found->first ||
      (unit - found->first) % found->step != 0)
    return unit;

  return static_cast<char16_t>(unit + found->delta);
}

} // unnamed namespace

bool encodeHfsName(const std::string &name, std::u16string &units,
                   std::string &error) {
  units.clear();

  if (!util::isUTF8(name)) {
    error = "the name is not valid UTF-8";
    return false;
  }

  std::u32string text;

  for (char32_t code : toCodePoints(platform::windows::utf8ToUtf16(name))) {
    if (code == 0xfffe || code == 0xffff) {
      error = "the name contains U+FFFE or U+FFFF";
      return false;
    }

    if (code == ':')
      text += U'/';
    else if (code == 0x2400)
      text += U'\0';
    else if (code >= 0x2000 && code < 0x3000)
      text += code;
    else if (code >= 0xf900 && code < 0xfb00)
      text += code;
    else
      appendDecomposed(code, text);
  }

  orderMarks(text);

  for (char32_t code : text)
    appendUTF16(code, units);

  if (units.size() > MaxHfsNameLength) {
    error = "the name is longer than 255 UTF-16 units";
    return false;
  }

  if (foldHfsName(units).empty()) {
    error = "the name is empty or has only characters that HFS+ ignores";
    return false;
  }

  return true;
}

bool encodeHfsAttributeName(const std::string &name, std::u16string &units,
                            std::string &error) {
  units.clear();

  if (!util::isUTF8(name)) {
    error = "the name of an attribute is not valid UTF-8";
    return false;
  }

  units = platform::windows::utf8ToUtf16(name);

  if (units.size() > MaxHfsAttributeNameLength) {
    error = "the name of an attribute is longer than 127 UTF-16 units";
    return false;
  }

  return true;
}

std::u16string foldHfsName(const std::u16string &units) {
  std::u16string key;
  key.reserve(units.size());

  for (char16_t unit : units) {
    if (!isIgnored(unit))
      key += fold(unit);
  }

  return key;
}

} // namespace image
