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

#include "common/base/util/glob.h"

namespace util {

namespace {

bool isInClass(const std::string &name, unsigned char c) {
  if (name == "alpha")
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
  if (name == "digit")
    return c >= '0' && c <= '9';
  if (name == "alnum")
    return isInClass("alpha", c) || isInClass("digit", c);
  if (name == "upper")
    return c >= 'A' && c <= 'Z';
  if (name == "lower")
    return c >= 'a' && c <= 'z';
  if (name == "space")
    return c == ' ' || (c >= '\t' && c <= '\r');
  if (name == "blank")
    return c == ' ' || c == '\t';
  if (name == "punct")
    return c > ' ' && c < 127 && !isInClass("alnum", c);
  if (name == "print")
    return c >= ' ' && c < 127;
  if (name == "graph")
    return c > ' ' && c < 127;
  if (name == "cntrl")
    return c < ' ' || c == 127;
  if (name == "xdigit")
    return isInClass("digit", c) || (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');

  return false;
}

// Matches the bracket expression that starts at pattern[at], the character
// after '['. 'next' is the position after the closing ']'. False in 'valid'
// if there is no closing ']'.
bool matchBracket(const std::string &pattern, size_t at, unsigned char c,
                  size_t &next, bool &valid) {
  bool negate = false;
  bool matched = false;
  bool first = true;
  valid = true;

  if (at < pattern.size() && (pattern[at] == '!' || pattern[at] == '^')) {
    negate = true;
    ++at;
  }

  for (;; first = false) {
    if (at >= pattern.size()) {
      valid = false;
      return false;
    }

    if (pattern[at] == ']' && !first) {
      next = at + 1;
      return matched != negate;
    }

    if (pattern[at] == '[' && at + 1 < pattern.size() &&
        pattern[at + 1] == ':') {
      const size_t end = pattern.find(":]", at + 2);

      if (end != std::string::npos) {
        matched = matched ||
                  isInClass(pattern.substr(at + 2, end - at - 2), c);
        at = end + 2;
        continue;
      }
    }

    if (pattern[at] == '\\' && at + 1 < pattern.size())
      ++at;

    const unsigned char low = static_cast<unsigned char>(pattern[at++]);
    unsigned char high = low;

    if (at + 1 < pattern.size() && pattern[at] == '-' &&
        pattern[at + 1] != ']') {
      ++at;

      if (pattern[at] == '\\' && at + 1 < pattern.size())
        ++at;

      high = static_cast<unsigned char>(pattern[at++]);
    }

    if (c >= low && c <= high)
      matched = true;
  }
}

bool matchFrom(const std::string &pattern, size_t p, const std::string &name,
               size_t n) {
  while (p < pattern.size()) {
    const char c = pattern[p];

    if (c == '*') {
      while (p < pattern.size() && pattern[p] == '*')
        ++p;

      if (p == pattern.size())
        return true;

      for (size_t at = n; at <= name.size(); ++at) {
        if (matchFrom(pattern, p, name, at))
          return true;
      }

      return false;
    }

    if (n >= name.size())
      return false;

    if (c == '?') {
      ++p;
      ++n;
    } else if (c == '[') {
      size_t next = 0;
      bool valid = true;
      const bool matched = matchBracket(
          pattern, p + 1, static_cast<unsigned char>(name[n]), next, valid);

      if (!valid) {
        if (name[n] != '[')
          return false;

        ++p;
        ++n;
        continue;
      }

      if (!matched)
        return false;

      p = next;
      ++n;
    } else {
      if (c == '\\') {
        // A backslash at the end of the pattern matches nothing.
        if (++p == pattern.size())
          return false;
      }

      if (pattern[p] != name[n])
        return false;

      ++p;
      ++n;
    }
  }

  return n == name.size();
}

} // unnamed namespace

bool matchGlob(const std::string &pattern, const std::string &name) {
  return matchFrom(pattern, 0, name, 0);
}

} // namespace util
