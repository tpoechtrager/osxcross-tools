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

#include "common/base/macho/archive.h"

#include <algorithm>
#include <cstring>

namespace macho {
namespace {

constexpr char ArchiveMagic[] = "!<arch>\n";
constexpr size_t MagicSize = 8;
constexpr size_t HeaderSize = 60;

// The decimal number of a header field, which ends with spaces.
bool readNumber(const char *field, size_t length, size_t &value) {
  value = 0;
  size_t i = 0;

  for (; i < length && field[i] >= '0' && field[i] <= '9'; ++i) {
    if (value > SIZE_MAX / 10 - 9)
      return false;

    value = value * 10 + static_cast<size_t>(field[i] - '0');
  }

  if (i == 0)
    return false;

  for (; i < length; ++i) {
    if (field[i] != ' ')
      return false;
  }

  return true;
}

// A name without the spaces, NULs and the slash that end it.
std::string trimName(std::string name) {
  while (!name.empty() && (name.back() == ' ' || name.back() == '\0'))
    name.pop_back();

  if (name.size() > 1 && name != "//" && name.back() == '/')
    name.pop_back();

  return name;
}

} // unnamed namespace

bool isArchive(const uint8_t *data, size_t size) {
  return size >= MagicSize && memcmp(data, ArchiveMagic, MagicSize) == 0;
}

bool parseArchive(const uint8_t *data, size_t size,
                  std::vector<ArchiveMember> &members, std::string &error) {
  members.clear();

  if (!isArchive(data, size)) {
    error = "not an archive";
    return false;
  }

  std::string names; // the "//" member of GNU ar
  // Names in it do not overlap. Without this limit, many members that name
  // the same long text would take far more memory than the archive.
  size_t namesLeft = size;

  for (size_t pos = MagicSize; pos < size;) {
    const char *header = reinterpret_cast<const char *>(data + pos);
    size_t length = 0;

    if (size - pos < HeaderSize || memcmp(header + 58, "`\n", 2) != 0 ||
        !readNumber(header + 48, 10, length) ||
        length > size - pos - HeaderSize) {
      error = "the archive is truncated or damaged";
      return false;
    }

    ArchiveMember member;
    member.offset = pos + HeaderSize;
    member.size = length;
    member.name = trimName(std::string(header, 16));
    pos += HeaderSize + length + (length & 1);

    if (member.name.compare(0, 3, "#1/") == 0) {
      size_t nameLength = 0;

      if (!readNumber(header + 3, 13, nameLength) || nameLength > member.size) {
        error = "the archive has a damaged member name";
        return false;
      }

      member.name = trimName(std::string(
          reinterpret_cast<const char *>(data + member.offset), nameLength));
      member.offset += nameLength;
      member.size -= nameLength;
    } else if (member.name == "//") {
      names.assign(reinterpret_cast<const char *>(data + member.offset),
                   member.size);
      continue;
    } else if (member.name.size() > 1 && member.name[0] == '/' &&
               member.name != "/SYM64") {
      size_t offset = 0;

      if (!readNumber(header + 1, 15, offset) || offset >= names.size()) {
        error = "the archive has a damaged member name";
        return false;
      }

      const size_t nameLength =
          std::min(names.find('\n', offset), names.size()) - offset;

      if (nameLength > namesLeft) {
        error = "the archive has a damaged member name";
        return false;
      }

      namesLeft -= nameLength;
      member.name = trimName(names.substr(offset, nameLength));
    }

    if (member.name == "/" || member.name == "/SYM64" ||
        member.name.compare(0, 9, "__.SYMDEF") == 0)
      continue;

    members.push_back(member);
  }

  return true;
}

} // namespace macho
