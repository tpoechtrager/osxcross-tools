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

#include "common/base/plist/load.h"

#include <map>
#include <utility>
#include <vector>

#include <stddef.h>

#include "common/base/plist/convert.h"
#include "common/base/plist/openstep.h"
#include "common/base/util/text.h"

namespace plist {
namespace {

// The text after a UTF-16 byte order mark as UTF-8. False for an odd number
// of bytes or a surrogate without its other half.
bool fromUTF16(const std::string &data, std::string &out) {
  if (data.size() % 2)
    return false;

  const bool bigEndian = data[0] == '\xfe';
  auto unit = [&](size_t pos) {
    const unsigned first = static_cast<unsigned char>(data[pos]);
    const unsigned second = static_cast<unsigned char>(data[pos + 1]);
    return bigEndian ? first << 8 | second : second << 8 | first;
  };

  for (size_t pos = 2; pos < data.size(); pos += 2) {
    unsigned code = unit(pos);

    if (code >= 0xdc00 && code < 0xe000)
      return false;

    if (code >= 0xd800 && code < 0xdc00) {
      pos += 2;

      if (pos >= data.size() || unit(pos) < 0xdc00 || unit(pos) >= 0xe000)
        return false;

      code = 0x10000 + ((code - 0xd800) << 10) + (unit(pos) - 0xdc00);
    }

    util::appendUTF8(out, code);
  }

  return true;
}

// Whether the XML declaration names ISO-8859-1.
bool isLatin1(const std::string &text) {
  if (text.compare(0, 5, "<?xml"))
    return false;

  const size_t end = text.find("?>");
  std::string declaration = text.substr(0, end);

  for (char &c : declaration) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }

  return declaration.find("iso-8859-1") != std::string::npos ||
         declaration.find("latin1") != std::string::npos;
}

std::string fromLatin1(const std::string &text) {
  std::string out;

  for (char c : text)
    util::appendUTF8(out, static_cast<unsigned char>(c));

  return out;
}

void removeRepeatedKeys(Value &value, bool firstWins) {
  if (value.type == Value::DICT) {
    std::map<std::string, size_t> places;
    size_t count = 0;

    for (size_t i = 0; i < value.keys.size(); ++i) {
      const auto added = places.insert(std::make_pair(value.keys[i], count));

      if (added.second) {
        if (count != i) {
          value.keys[count] = std::move(value.keys[i]);
          value.values[count] = std::move(value.values[i]);
        }

        ++count;
      } else if (!firstWins) {
        value.values[added.first->second] = std::move(value.values[i]);
      }
    }

    value.keys.resize(count);
    value.values.resize(count);
  }

  for (Value &member : value.values)
    removeRepeatedKeys(member, firstWins);
}

bool isBlank(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
         c == '\v';
}

bool loadText(const std::string &text, bool json, Loaded &loaded) {
  size_t start = text.compare(0, 3, "\xef\xbb\xbf") ? 0 : 3;

  while (start < text.size() && isBlank(text[start]))
    ++start;

  loaded.format = OPENSTEP_FORMAT;

  if (start == text.size()) {
    loaded.value = makeDict();
    return true;
  }

  if (text[start] == '<') {
    if (parseLenientXML(text, loaded.value, loaded.error)) {
      loaded.format = XML_FORMAT;
      return true;
    }

    // OpenStep data, "<0fbd>", starts the same way.
    std::string error;

    if (parseOpenStep(text.substr(start), loaded.value, error)) {
      loaded.error.clear();
      return true;
    }

    loaded.format = XML_FORMAT;

    if (json && !parseJSON(text.substr(start), loaded.value, loaded.jsonError))
      loaded.value = Value();

    return false;
  }

  if (parseStrings(text.substr(start), loaded.value, loaded.error))
    return true;

  if (!json)
    return false;

  if (parseJSON(text.substr(start), loaded.value, loaded.jsonError)) {
    loaded.format = JSON_FORMAT;
    loaded.error.clear();
    return true;
  }

  return false;
}

} // unnamed namespace

bool load(const std::string &data, bool json, Loaded &loaded) {
  loaded = Loaded();

  if (data.empty()) {
    loaded.error = "Cannot parse a NULL or zero-length data";
    return false;
  }

  if (!data.compare(0, 6, "bplist")) {
    loaded.format = BINARY_FORMAT;

    if (!parseBinary(data, loaded.value, loaded.hasSet)) {
      loaded.error = "Invalid binary property list";
      return false;
    }

    removeRepeatedKeys(loaded.value, /*firstWins=*/true);
    canonicalize(loaded.value);
    return true;
  }

  std::string text;

  if (!data.compare(0, 2, "\xff\xfe") || !data.compare(0, 2, "\xfe\xff")) {
    if (!fromUTF16(data, text)) {
      loaded.error = "Unable to convert string to correct encoding";
      return false;
    }
  } else if (isLatin1(data)) {
    text = fromLatin1(data);
  } else {
    // XML that ends with NUL bytes is read, as by parse().
    const size_t end = data.find_last_not_of('\0');
    text = data.substr(0, end == std::string::npos ? 0 : end + 1);

    if (!util::isUTF8(text)) {
      loaded.error = "Unable to convert string to correct encoding";
      return false;
    }
  }

  if (!loadText(text, json, loaded))
    return false;

  removeRepeatedKeys(loaded.value, /*firstWins=*/false);
  canonicalize(loaded.value);
  return true;
}

} // namespace plist
