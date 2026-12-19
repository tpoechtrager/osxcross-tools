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

#ifndef XC_UNPACK_LISTING_LISTING_H
#define XC_UNPACK_LISTING_LISTING_H

// The lines of "ls". Every entry is one line of fields separated by tabs:
//
//   path type mode uid gid mtime size link [sha1]
//
// 'type' is file, dir, symlink, hardlink or other. 'mode' is the
// permission bits in octal (the setuid, setgid and sticky bits included).
// 'link' is the target of a symbolic link, or the path of the file that a
// hard link refers to. A field that the format does not have, or that the
// archive does not give, is "-". The sha1 column is there with -s. The
// listing of HFS+ volumes has its own columns (see handler/udif.cpp).
//
// Control characters (below 0x20 and 0x7f) and backslashes in paths and
// link targets are written as \xNN and \\, unless the raw form is wanted,
// so that one entry is always one line.

#include <cstdint>
#include <string>

#include "io/output.h"

namespace listing {

// The marker of a missing field.
const char *const Missing = "-";

struct Entry {
  enum Type { FILE, DIRECTORY, SYMLINK, HARDLINK, OTHER };

  Entry()
      : type(FILE), hasMode(false), mode(0), hasUid(false), uid(0),
        hasGid(false), gid(0), hasMtime(false), mtime(0), hasSize(false),
        size(0) {}

  std::string path;
  Type type;
  bool hasMode;
  uint32_t mode;
  bool hasUid;
  uint32_t uid;
  bool hasGid;
  uint32_t gid;
  bool hasMtime;
  int64_t mtime;
  bool hasSize;
  uint64_t size;
  std::string link;
  // The SHA-1 as hexadecimal text, or "ERROR <reason>"; empty without -s.
  std::string hash;
};

const char *typeName(Entry::Type type);

// Control characters and backslashes as \xNN and \\.
std::string escape(const std::string &text);

// Writes the line of the entry; 'withHash' adds the sha1 column. False if the
// output failed.
bool writeEntry(io::Output &output, const Entry &entry, bool raw,
                bool withHash);

} // namespace listing

#endif // XC_UNPACK_LISTING_LISTING_H
