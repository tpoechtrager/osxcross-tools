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

#include "common/util/text.h"

namespace util {

void appendUTF8(std::string &out, unsigned code) {
  if (code < 0x80) {
    out += static_cast<char>(code);
  } else if (code < 0x800) {
    out += static_cast<char>(0xC0 | (code >> 6));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else if (code < 0x10000) {
    out += static_cast<char>(0xE0 | (code >> 12));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (code >> 18));
    out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  }
}

std::string encodeBase64(const std::string &data) {
  static const char Alphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string text;
  text.reserve((data.size() + 2) / 3 * 4);

  for (size_t i = 0; i < data.size(); i += 3) {
    const size_t left = data.size() - i;
    unsigned group = static_cast<unsigned char>(data[i]) << 16;

    if (left > 1)
      group |= static_cast<unsigned char>(data[i + 1]) << 8;

    if (left > 2)
      group |= static_cast<unsigned char>(data[i + 2]);

    text += Alphabet[group >> 18];
    text += Alphabet[(group >> 12) & 63];
    text += left > 1 ? Alphabet[(group >> 6) & 63] : '=';
    text += left > 2 ? Alphabet[group & 63] : '=';
  }

  return text;
}

bool decodeBase64(const std::string &text, std::string &out) {
  unsigned buffer = 0;
  int bits = 0;
  int padding = 0;
  size_t numChars = 0; // data characters

  for (char c : text) {
    int sextet;

    if (c >= 'A' && c <= 'Z')
      sextet = c - 'A';
    else if (c >= 'a' && c <= 'z')
      sextet = c - 'a' + 26;
    else if (c >= '0' && c <= '9')
      sextet = c - '0' + 52;
    else if (c == '+')
      sextet = 62;
    else if (c == '/')
      sextet = 63;
    else if (c == '=') {
      ++padding;
      continue;
    } else if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      continue;
    } else {
      return false;
    }

    if (padding)
      return false;

    ++numChars;
    buffer = (buffer << 6) | static_cast<unsigned>(sextet);
    bits += 6;

    if (bits >= 8) {
      bits -= 8;
      out += static_cast<char>((buffer >> bits) & 0xFF);
    }
  }

  const size_t lastGroup = numChars % 4;

  if (lastGroup == 1)
    return false;

  if (!padding)
    return true;

  return lastGroup && lastGroup + padding == 4;
}

} // namespace util
