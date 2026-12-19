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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "listing/listing.h"

#include <cstdio>

namespace listing {

namespace {

std::string number(bool present, unsigned long long value) {
  return present ? std::to_string(value) : Missing;
}

} // unnamed namespace

const char *typeName(Entry::Type type) {
  static const char *const Names[] = {"file", "dir", "symlink", "hardlink",
                                      "other"};
  return Names[type];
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

bool writeEntry(io::Output &output, const Entry &entry, bool raw,
                bool withHash) {
  std::string line = raw ? entry.path : escape(entry.path);
  line += '\t';
  line += typeName(entry.type);
  line += '\t';

  if (entry.hasMode) {
    char mode[16];
    snprintf(mode, sizeof(mode), "%o", entry.mode & 07777);
    line += mode;
  } else {
    line += Missing;
  }

  line += '\t' + number(entry.hasUid, entry.uid);
  line += '\t' + number(entry.hasGid, entry.gid);
  line += '\t';
  line += entry.hasMtime ? std::to_string(static_cast<long long>(entry.mtime))
                         : std::string(Missing);
  line += '\t' + number(entry.hasSize, entry.size);
  line += '\t';

  if (entry.link.empty())
    line += Missing;
  else
    line += raw ? entry.link : escape(entry.link);

  if (withHash)
    line += '\t' + (entry.hash.empty() ? std::string(Missing) : entry.hash);

  line += '\n';
  return output.write(reinterpret_cast<const uint8_t *>(line.data()),
                      line.size());
}

} // namespace listing
