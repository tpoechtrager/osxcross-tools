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

#include "common/base/util/text.h"

#include <cstdint>
#include <cstdio>

namespace util {

bool startsWith(const std::string &text, const std::string &prefix) {
  return text.compare(0, prefix.size(), prefix) == 0;
}

bool endsWith(const std::string &text, const std::string &suffix) {
  return text.size() >= suffix.size() &&
         text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

namespace {

std::string trimSet(const std::string &text, const char *set) {
  const size_t first = text.find_first_not_of(set);

  if (first == std::string::npos)
    return std::string();

  return text.substr(first, text.find_last_not_of(set) + 1 - first);
}

} // unnamed namespace

std::string trimSpace(const std::string &text) {
  return trimSet(text, " \t\r\n");
}

std::string escape(const std::string &text) {
  static const char Digits[] = "0123456789abcdef";
  std::string result;

  for (char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (c == '\\') {
      result += "\\\\";
    } else if (byte < 0x20 || byte == 0x7f) {
      result += "\\x";
      result += Digits[byte >> 4];
      result += Digits[byte & 15];
    } else {
      result += c;
    }
  }

  return result;
}

std::string trimBlanks(const std::string &text) { return trimSet(text, " \t"); }

std::string asciiLower(const std::string &text) {
  std::string out = text;

  for (char &c : out) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }

  return out;
}

std::string toSentence(const std::string &message) {
  std::string sentence = message;

  if (sentence.empty())
    return sentence;

  if (sentence[0] >= 'a' && sentence[0] <= 'z')
    sentence[0] = static_cast<char>(sentence[0] - 'a' + 'A');

  if (sentence.back() != '.' && sentence.back() != ')')
    sentence += '.';

  return sentence;
}

bool isUTF8(const std::string &text) {
  for (size_t i = 0; i < text.size();) {
    const unsigned char c = static_cast<unsigned char>(text[i]);

    if (c < 0x80) {
      ++i;
      continue;
    }

    size_t length;
    unsigned code;

    if (c >= 0xC2 && c <= 0xDF) {
      length = 2;
      code = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
      length = 3;
      code = c & 0x0F;
    } else if (c >= 0xF0 && c <= 0xF4) {
      length = 4;
      code = c & 0x07;
    } else {
      return false;
    }

    if (i + length > text.size())
      return false;

    for (size_t j = 1; j < length; ++j) {
      const unsigned char next = static_cast<unsigned char>(text[i + j]);

      if ((next & 0xC0) != 0x80)
        return false;

      code = code << 6 | (next & 0x3F);
    }

    if ((length == 3 && code < 0x800) || (length == 4 && code < 0x10000) ||
        code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF))
      return false;

    i += length;
  }

  return true;
}

size_t decodeUTF8(const std::string &text, size_t at, uint32_t &code) {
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

std::string escapeControls(const std::string &text) {
  std::string result;

  for (size_t at = 0; at < text.size();) {
    uint32_t code = 0;
    const size_t length = decodeUTF8(text, at, code);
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

bool scaleDecimal(const std::string &text, uint64_t factor, uint64_t &result) {
  size_t at = 0;
  uint64_t whole = 0;
  bool large = false;

  for (; at < text.size() && text[at] >= '0' && text[at] <= '9'; ++at) {
    const unsigned digit = static_cast<unsigned>(text[at] - '0');

    if (whole > (UINT64_MAX - digit) / 10)
      large = true;
    else
      whole = whole * 10 + digit;
  }

  size_t digits = at;
  const size_t point = at;

  if (at < text.size() && text[at] == '.') {
    for (++at; at < text.size() && text[at] >= '0' && text[at] <= '9'; ++at)
      ++digits;
  }

  if (digits == 0 || at != text.size())
    return false;

  // The fraction of the factor rounded down, from its last digit on. No step
  // passes 10 times the factor.
  uint64_t part = 0;

  for (size_t i = text.size(); i > point + 1; --i)
    part = (static_cast<uint64_t>(text[i - 1] - '0') * factor + part) / 10;

  if (large || (factor != 0 && whole > (UINT64_MAX - part) / factor))
    result = UINT64_MAX;
  else
    result = whole * factor + part;

  return true;
}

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

namespace {

// The code point at 'i' and the length of its UTF-8 sequence, or 0 for bytes
// that are no UTF-8.
size_t decode(const std::string &text, size_t i, uint32_t &code) {
  const unsigned char first = static_cast<unsigned char>(text[i]);
  const size_t length = first < 0x80   ? 1
                        : first < 0xc2 ? 0
                        : first < 0xe0 ? 2
                        : first < 0xf0 ? 3
                        : first < 0xf5 ? 4
                                       : 0;
  if (!length || length > text.size() - i ||
      !isUTF8(text.substr(i, length)))
    return 0;
  code = first & (length == 1 ? 0x7f : 0x3f >> (length - 1));
  for (size_t j = 1; j < length; ++j)
    code = code << 6 | (static_cast<unsigned char>(text[i + j]) & 0x3f);
  return length;
}

} // unnamed namespace

std::string clean(const std::string &text) {
  std::string result;
  for (size_t i = 0; i < text.size();) {
    uint32_t code = 0;
    const size_t length = decode(text, i, code);
    const bool control = code < 0x20 || (code >= 0x7f && code < 0xa0) ||
                         (code >= 0x200e && code <= 0x200f) ||
                         (code >= 0x202a && code <= 0x202e) ||
                         (code >= 0x2066 && code <= 0x2069) ||
                         code == 0xfffe || code == 0xffff;
    if (!length || control)
      result += '?';
    else
      result.append(text, i, length);
    i += length ? length : 1;
  }
  return result;
}

} // namespace util
