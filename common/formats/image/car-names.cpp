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

#include "common/formats/image/car-names.h"

#include <algorithm>
#include <set>
#include <utility>

#include "common/base/util/text.h"
#include "common/formats/image/apfs/name-tables.h"
#include "common/formats/image/apfs/names.h"

namespace image {
namespace {

// The Hangul syllables and the parts they are made of (Unicode 17, 3.12).
const uint32_t SyllableFirst = 0xac00;
const uint32_t SyllableCount = 11172;
const uint32_t LeadFirst = 0x1100;
const uint32_t LeadCount = 19;
const uint32_t VowelFirst = 0x1161;
const uint32_t VowelCount = 21;
const uint32_t TailBase = 0x11a7; // stands for no tail
const uint32_t TailCount = 28;

// CompositionExclusions.txt: code points that have a decomposition and are
// never the result of a composition.
const apfs::ApfsRange Exclusions[] = {
    {0x0958, 0x095f},   {0x09dc, 0x09dd},  {0x09df, 0x09df}, {0x0a33, 0x0a33},
    {0x0a36, 0x0a36},   {0x0a59, 0x0a5b},  {0x0a5e, 0x0a5e}, {0x0b5c, 0x0b5d},
    {0x0f43, 0x0f43},   {0x0f4d, 0x0f4d},  {0x0f52, 0x0f52}, {0x0f57, 0x0f57},
    {0x0f5c, 0x0f5c},   {0x0f69, 0x0f69},  {0x0f76, 0x0f76}, {0x0f78, 0x0f78},
    {0x0f93, 0x0f93},   {0x0f9d, 0x0f9d},  {0x0fa2, 0x0fa2}, {0x0fa7, 0x0fa7},
    {0x0fac, 0x0fac},   {0x0fb9, 0x0fb9},  {0x2adc, 0x2adc}, {0xfb1d, 0xfb4e},
    {0x1d15e, 0x1d164}, {0x1d1bb, 0x1d1c0}};

bool isExcluded(uint32_t code) {
  for (const apfs::ApfsRange &range : Exclusions)
    if (code >= range.first && code <= range.last)
      return true;
  return false;
}

unsigned getCombiningClass(uint32_t code) {
  const apfs::ApfsClassRange *end =
      apfs::ApfsClassRanges + apfs::ApfsClassRangeCount;
  const apfs::ApfsClassRange *found =
      std::lower_bound(apfs::ApfsClassRanges, end, code,
                       [](const apfs::ApfsClassRange &range, uint32_t value) {
                         return range.last < value;
                       });
  return found != end && code >= found->first ? found->combiningClass : 0;
}

class Compositions {
public:
  Compositions() {
    // The table has full decompositions. All but the last code point of one
    // are the decomposition of another entry, so the short ones come first.
    for (size_t length = 2; length <= 4; ++length)
      for (size_t i = 0; i < apfs::ApfsDecompositionCount; ++i) {
        const apfs::ApfsMapping &mapping = apfs::ApfsDecompositions[i];
        const uint32_t *data = apfs::ApfsDecompositionData + mapping.offset;
        if (mapping.length != length || isExcluded(mapping.code) ||
            getCombiningClass(data[0]))
          continue;
        uint32_t first = data[0];
        for (size_t j = 1; j + 1 < length && first; ++j)
          first = find(first, data[j]);
        // A second code point with the same decomposition, such as U+212B
        // beside U+00C5, has the larger number and is not used.
        if (first)
          pairs.insert(std::make_pair(std::make_pair(first, data[length - 1]),
                                      mapping.code));
      }
  }

  // 0 if the two do not compose.
  uint32_t find(uint32_t first, uint32_t second) const {
    if (first >= LeadFirst && first < LeadFirst + LeadCount &&
        second >= VowelFirst && second < VowelFirst + VowelCount)
      return SyllableFirst +
             ((first - LeadFirst) * VowelCount + (second - VowelFirst)) *
                 TailCount;
    if (first >= SyllableFirst && first < SyllableFirst + SyllableCount &&
        (first - SyllableFirst) % TailCount == 0 && second > TailBase &&
        second < TailBase + TailCount)
      return first + (second - TailBase);
    const auto found = pairs.find(std::make_pair(first, second));
    return found == pairs.end() ? 0 : found->second;
  }

private:
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> pairs;
};

std::string encode(const std::u32string &text) {
  std::string out;
  for (char32_t code : text)
    util::appendUTF8(out, code);
  return out;
}

// The canonical composition algorithm (Unicode 17, 3.11).
std::u32string compose(const std::u32string &text) {
  static const Compositions Table;

  std::u32string out;
  size_t starter = std::u32string::npos;
  unsigned lastClass = 0;
  for (char32_t code : text) {
    const unsigned combiningClass = getCombiningClass(code);
    // A mark is blocked if one of the same class is between it and the
    // starter, and a starter if anything is.
    const bool adjacent = starter + 1 == out.size();
    if (starter != std::u32string::npos &&
        (adjacent || lastClass < combiningClass)) {
      const uint32_t composed = Table.find(out[starter], code);
      if (composed) {
        out[starter] = static_cast<char32_t>(composed);
        continue;
      }
    }
    if (!combiningClass)
      starter = out.size();
    lastClass = combiningClass;
    out += code;
  }
  return out;
}

} // unnamed namespace

bool checkCarName(const std::string &name, std::string &error) {
  if (name.empty())
    error = "the name of an asset is empty";
  else if (!util::isUTF8(name))
    error = "the name of an asset is not valid UTF-8";
  else if (name.find('\0') != std::string::npos)
    error = "the name of an asset contains a NUL";
  else
    return true;
  return false;
}

std::string composeCarName(const std::string &name) {
  return encode(compose(apfs::getNameKey(name, /*caseSensitive=*/true)));
}

std::string decomposeCarName(const std::string &name) {
  return encode(apfs::getNameKey(name, /*caseSensitive=*/true));
}

namespace {

// The hash of the UTF-16 code units of 'text'.
uint16_t hashText(const std::u32string &text) {
  uint64_t value = 0x189d7;
  const auto add = [&](uint32_t unit) { value = value * 33 + unit; };
  for (uint32_t code : text) {
    if (code < 0x10000) {
      add(code);
    } else {
      add(0xd800 + ((code - 0x10000) >> 10));
      add(0xdc00 + ((code - 0x10000) & 0x3ff));
    }
  }

  uint32_t hash = 0;
  for (int shift = 0; shift < 64; shift += 16)
    hash = hash * 33 + ((value >> shift) & 0xffff);
  hash &= 0xffff;
  return static_cast<uint16_t>(hash ? hash : 1);
}

} // unnamed namespace

uint16_t hashCarName(const std::string &name) {
  return hashText(compose(apfs::getNameKey(name, /*caseSensitive=*/true)));
}

uint16_t hashCarLocale(const std::string &locale) {
  return hashText(apfs::decodeName(locale));
}

bool assignCarIdentifiers(const std::vector<std::string> &names,
                          std::map<std::string, uint16_t> &identifiers,
                          std::string &error) {
  identifiers.clear();
  for (const std::string &name : names) {
    if (!checkCarName(name, error))
      return false;
    identifiers[composeCarName(name)] = 0;
  }
  if (identifiers.size() > UINT16_MAX) {
    error = "the catalog has more than 65535 names";
    return false;
  }

  std::set<uint16_t> used;
  bool collision = false;
  for (auto &entry : identifiers) {
    const uint16_t hash = hashCarName(entry.first);
    if (used.insert(hash).second)
      entry.second = hash;
    else
      collision = true;
  }
  if (!collision)
    return true;

  std::set<uint16_t> unused;
  for (uint32_t number = 1; number <= UINT16_MAX; ++number)
    if (!used.count(static_cast<uint16_t>(number)))
      unused.insert(unused.end(), static_cast<uint16_t>(number));
  for (auto &entry : identifiers) {
    if (entry.second)
      continue;
    auto next = unused.upper_bound(hashCarName(entry.first));
    if (next == unused.end())
      next = unused.begin();
    entry.second = *next;
    unused.erase(next);
  }
  return true;
}

} // namespace image
