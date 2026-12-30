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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#include "info/print.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace info {

namespace {

// The length of the UTF-8 sequence at 'at' and its code point; 0 for bytes
// that are none.
size_t decode(const std::string &text, size_t at, uint32_t &code) {
  const uint8_t first = static_cast<uint8_t>(text[at]);
  const size_t length = first < 0x80             ? 1
                        : (first & 0xe0) == 0xc0 ? 2
                        : (first & 0xf0) == 0xe0 ? 3
                        : (first & 0xf8) == 0xf0 ? 4
                                                 : 0;

  if (length == 0 || length > text.size() - at)
    return 0;

  code = length == 1 ? first : first & (0x7f >> length);

  for (size_t i = 1; i < length; ++i) {
    const uint8_t next = static_cast<uint8_t>(text[at + i]);

    if ((next & 0xc0) != 0x80)
      return 0;

    code = code << 6 | (next & 0x3f);
  }

  // No longer form than needed, no surrogate, nothing behind the last.
  static const uint32_t Least[] = {0, 0, 0x80, 0x800, 0x10000};

  if (code < Least[length] || (code >= 0xd800 && code <= 0xdfff) ||
      code > 0x10ffff)
    return 0;

  return length;
}

// Control characters and bytes that are no UTF-8 as \xNN.
std::string cleanForTerminal(const std::string &text) {
  std::string result;

  for (size_t at = 0; at < text.size();) {
    uint32_t code = 0;
    const size_t length = decode(text, at, code);
    const size_t next = at + (length ? length : 1);

    if (length && code >= 0x20 && !(code >= 0x7f && code <= 0x9f)) {
      result.append(text, at, length);
    } else {
      for (size_t i = at; i < next; ++i) {
        char hex[5];
        snprintf(hex, sizeof(hex), "\\x%02x", static_cast<uint8_t>(text[i]));
        result += hex;
      }
    }

    at = next;
  }

  return result;
}

std::string cleanString(const std::string &text) {
  std::string result;

  for (size_t at = 0; at < text.size();) {
    uint32_t code = 0;
    const size_t length = decode(text, at, code);
    const bool allowed =
        length &&
        (code >= 0x20 || code == '\t' || code == '\n' || code == '\r') &&
        code != 0xfffe && code != 0xffff;

    if (allowed)
      result.append(text, at, length);
    else
      result += "\xef\xbf\xbd";

    at += length ? length : 1;
  }

  return result;
}

std::string formatScalar(const plist::Value &value) {
  if (value.type != plist::Value::REAL)
    return cleanForTerminal(value.string);

  // The text has less digits than the property list.
  char text[32];
  snprintf(text, sizeof(text), "%.7g", strtod(value.string.c_str(), nullptr));
  return text;
}

void printMembers(const plist::Value &dict, const char *indent,
                  std::ostream &out) {
  for (size_t i = 0; i < dict.size(); ++i)
    out << indent << dict.keys[i] << ": " << formatScalar(dict.values[i])
        << '\n';
}

} // unnamed namespace

plist::Value cleanForXML(const plist::Value &facts) {
  plist::Value result = facts;

  if (result.isString())
    result.string = cleanString(result.string);

  for (plist::Value &value : result.values)
    value = cleanForXML(value);

  return result;
}

void printText(const plist::Value &facts, std::ostream &out) {
  for (size_t i = 0; i < facts.size(); ++i) {
    const std::string &key = facts.keys[i];
    const plist::Value &value = facts.values[i];

    if (value.isDict()) {
      out << "\n\t" << key << ":\n";
      printMembers(value, "\t\t", out);
    } else if (value.isArray()) {
      out << "\n\t" << key << '\n';

      for (size_t n = 0; n < value.size(); ++n) {
        out << "\t\t" << n << ":\n";
        printMembers(value.values[n], "\t\t\t", out);
      }
    } else {
      out << key << ": " << formatScalar(value) << '\n';
    }
  }
}

} // namespace info
