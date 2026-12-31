/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#include "debugger/gdb-protocol.h"
#include <cstring>

namespace gdbproto {

const char HexDigits[] = "0123456789abcdef";

std::string toHex(const void *p, size_t n) {
  std::string s;
  const uint8_t *b = (const uint8_t *)p;

  for (size_t i = 0; i < n; i++) {
    s += HexDigits[b[i] >> 4];
    s += HexDigits[b[i] & 15];
  }

  return s;
}

int hexDigit(char c) {
  return c >= '0' && c <= '9'   ? c - '0'
         : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                : -1;
}

bool fromHex(const std::string &s, std::vector<uint8_t> &out) {
  if (s.size() % 2)
    return false;

  out.clear();

  for (size_t i = 0; i < s.size(); i += 2) {
    int h = hexDigit(s[i]), l = hexDigit(s[i + 1]);

    if (h < 0 || l < 0)
      return false;

    out.push_back((uint8_t)(h << 4 | l));
  }

  return true;
}

// A hex number at POS; POS moves past it. False when there is none.
bool hexNum(const std::string &s, size_t &pos, uint64_t &v) {
  size_t start = pos;
  v = 0;

  while (pos < s.size() && hexDigit(s[pos]) >= 0)
    v = v << 4 | (uint64_t)hexDigit(s[pos++]);

  return pos > start;
}

// A thread id of the protocol: hex, 0 (any) or -1 (all), both 0 here.
uint64_t threadArg(const std::string &s) {
  if (s.empty() || s == "-1" || s == "0")
    return 0;

  size_t pos = 0;
  uint64_t v = 0;
  hexNum(s, pos, v);
  return v;
}

bool startsWith(const std::string &s, const char *p) {
  return s.compare(0, strlen(p), p) == 0;
}

} // namespace gdbproto
