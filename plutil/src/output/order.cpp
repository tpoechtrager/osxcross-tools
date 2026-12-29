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
 *  exception for OpenSSL; see plutil/COPYING.                   *
 ***********************************************************************/

#include "output/order.h"

#include <algorithm>
#include <cstdint>

namespace output {

namespace {

enum Group { SPACE, PUNCTUATION, SYMBOL, DIGIT, LETTER, OTHER };

// A character of a key: what it compares by at each level.
struct Element {
  Group group;
  uint32_t primary;  // the rank in the group; the value of a digit run
  uint32_t accent;
  uint32_t variant;  // case and width
  uint32_t zeros;    // leading zeros of a digit run
  std::string digits; // of a digit run, without the leading zeros
};

// The code point at pos of UTF-8 text; pos moves behind it.
uint32_t decode(const std::string &text, size_t &pos) {
  const unsigned char lead = static_cast<unsigned char>(text[pos++]);
  uint32_t code = lead;
  int more = 0;

  if (lead >= 0xf0) {
    code = lead & 0x07;
    more = 3;
  } else if (lead >= 0xe0) {
    code = lead & 0x0f;
    more = 2;
  } else if (lead >= 0xc0) {
    code = lead & 0x1f;
    more = 1;
  }

  for (; more && pos < text.size(); --more)
    code = code << 6 | (static_cast<unsigned char>(text[pos++]) & 0x3f);

  return code;
}

// The order of ASCII punctuation in the Unicode collation.
const char Punctuation[] = "_-,;:!?.'\"()[]{}@*/\\&#%`^+<=>|~$";

// The letter that U+00C0 to U+017F stand for with an accent; 0 for those that
// are none.
char baseLetter(uint32_t code) {
  static const char Latin1[] =
      "AAAAAA\0CEEEEIIII\0NOOOOO\0OUUUUY\0\0"
      "aaaaaa\0ceeeeiiii\0nooooo\0ouuuuy\0y";
  static const char ExtendedA[] =
      "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIi\0\0JjKk\0LlLlLlLl"
      "LlNnNnNn\0\0\0OoOoOo\0\0RrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZz\0";

  if (code >= 0xc0 && code <= 0xff)
    return Latin1[code - 0xc0];

  if (code >= 0x100 && code <= 0x17f)
    return ExtendedA[code - 0x100];

  return 0;
}

Element classify(uint32_t code) {
  Element element = {OTHER, code, 0, 0, 0, std::string()};
  uint32_t letter = 0;
  uint32_t variant = 0;

  if (code == ' ' || (code >= '\t' && code <= '\r') || code == 0xa0) {
    element.group = SPACE;
  } else if (code < 0x80) {
    if (code >= '0' && code <= '9') {
      element.group = DIGIT;
    } else if ((code | 0x20) >= 'a' && (code | 0x20) <= 'z') {
      letter = code;
    } else {
      element.group = PUNCTUATION;

      for (size_t i = 0; Punctuation[i]; ++i) {
        if (static_cast<uint32_t>(Punctuation[i]) == code)
          element.primary = static_cast<uint32_t>(i);
      }
    }
  } else if (const char base = baseLetter(code)) {
    letter = static_cast<unsigned char>(base);
    element.accent = code;
  } else if (code >= 0xff21 && code <= 0xff5a &&
             (code <= 0xff3a || code >= 0xff41)) {
    letter = code - 0xfee0;
    variant = 2;
  } else if (code >= 0x1d400 && code <= 0x1d6a3) {
    const uint32_t index = (code - 0x1d400) % 52;
    letter = index < 26 ? 'A' + index : 'a' + index - 26;
    variant = 4;
  } else if ((code >= 0x2000 && code < 0x2c00) || code >= 0x1f000) {
    element.group = SYMBOL;
  }

  if (letter) {
    element.group = LETTER;
    element.primary = letter | 0x20;
    element.variant = variant + (letter >= 'A' && letter <= 'Z');
  }

  return element;
}

std::vector<Element> split(const std::string &text) {
  std::vector<Element> elements;

  for (size_t pos = 0; pos < text.size();) {
    const uint32_t code = decode(text, pos);

    // A combining accent counts at the accent level of the letter before it.
    if (code >= 0x300 && code < 0x370 && !elements.empty()) {
      elements.back().accent = code;
      continue;
    }

    Element element = classify(code);

    if (element.group == DIGIT) {
      element.primary = 0;
      size_t start = pos - 1;

      while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9')
        ++pos;

      std::string run = text.substr(start, pos - start);
      const size_t first = run.find_first_not_of('0');
      const size_t zeros =
          first == std::string::npos ? run.size() - 1 : first;
      element.zeros = static_cast<uint32_t>(zeros);
      element.digits = run.substr(zeros);
    }

    elements.push_back(element);
  }

  return elements;
}

int compare(uint32_t a, uint32_t b) { return a < b ? -1 : a > b; }

int comparePrimary(const Element &a, const Element &b) {
  if (a.group != b.group)
    return compare(a.group, b.group);

  if (a.group == DIGIT) {
    if (a.digits.size() != b.digits.size())
      return compare(static_cast<uint32_t>(a.digits.size()),
                     static_cast<uint32_t>(b.digits.size()));

    return a.digits.compare(b.digits);
  }

  return compare(a.primary, b.primary);
}

} // unnamed namespace

bool lessKey(const std::string &a, const std::string &b) {
  const std::vector<Element> x = split(a), y = split(b);

  for (size_t i = 0; i < x.size() && i < y.size(); ++i) {
    if (const int order = comparePrimary(x[i], y[i]))
      return order < 0;
  }

  if (x.size() != y.size())
    return x.size() < y.size();

  uint32_t Element::*const levels[] = {&Element::accent, &Element::variant,
                                       &Element::zeros};

  for (const auto level : levels) {
    for (size_t i = 0; i < x.size(); ++i) {
      if (const int order = compare(x[i].*level, y[i].*level))
        return order < 0;
    }
  }

  return a < b;
}

std::vector<size_t> sortKeys(const plist::Value &dict) {
  std::vector<size_t> order;

  for (size_t i = 0; i < dict.keys.size(); ++i)
    order.push_back(i);

  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
    return lessKey(dict.keys[a], dict.keys[b]);
  });
  return order;
}

} // namespace output
