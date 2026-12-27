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

#include "common/formats/archive/cpio-writer.h"

#include <algorithm>

namespace archive {

namespace {

// The name of the entry that ends an archive.
const char *const TrailerName = "TRAILER!!!";

// Appends 'value' as 'width' octal digits.
bool appendOctal(std::string &header, uint64_t value, int width) {
  if (width * 3 < 64 && value >> (width * 3) != 0)
    return false;

  for (int i = width - 1; i >= 0; --i)
    header += static_cast<char>('0' + ((value >> (i * 3)) & 7));

  return true;
}

} // unnamed namespace

bool CpioWriter::put(const uint8_t *data, size_t size, std::string &error) {
  if (size != 0 && !output.write(data, size)) {
    error = "cannot write the cpio archive";
    return false;
  }

  written += size;
  return true;
}

bool CpioWriter::addEntry(const CpioEntry &entry, std::string &error) {
  // Readers would take it for the end of the archive.
  if (entry.name == TrailerName) {
    error = std::string("the cpio name '") + TrailerName + "' is reserved";
    return false;
  }

  return writeHeader(entry, error);
}

bool CpioWriter::writeHeader(const CpioEntry &entry, std::string &error) {
  if (dataLeft != 0) {
    error = "the data of a cpio entry is not complete";
    return false;
  }

  if (entry.name.empty() || entry.name.find('\0') != std::string::npos) {
    error = "invalid cpio name";
    return false;
  }

  const uint64_t fields[10] = {entry.dev,   entry.ino,  entry.mode,
                               entry.uid,   entry.gid,  entry.nlink,
                               entry.rdev,  entry.mtime,
                               entry.name.size() + 1,   entry.size};
  static const int Widths[10] = {6, 6, 6, 6, 6, 6, 6, 11, 6, 11};
  std::string header = "070707";

  for (int i = 0; i < 10; ++i) {
    if (!appendOctal(header, fields[i], Widths[i])) {
      error = "a value of '" + entry.name + "' is too large for cpio";
      return false;
    }
  }

  header += entry.name;
  header += '\0';

  if (!put(reinterpret_cast<const uint8_t *>(header.data()), header.size(),
           error))
    return false;

  dataLeft = entry.size;
  nextInode = std::max(nextInode, entry.ino + 1);
  return true;
}

bool CpioWriter::writeData(const uint8_t *data, size_t size,
                           std::string &error) {
  if (size > dataLeft) {
    error = "a cpio entry has more data than its size";
    return false;
  }

  dataLeft -= size;
  return put(data, size, error);
}

bool CpioWriter::finish(std::string &error) {
  CpioEntry trailer;
  trailer.name = TrailerName;
  // The largest number of six octal digits has no successor.
  trailer.ino = std::min<uint64_t>(nextInode, 0777777);
  trailer.nlink = 1;

  if (!writeHeader(trailer, error))
    return false;

  static const uint8_t Zeros[512] = {0};
  const size_t rest = static_cast<size_t>(512 - written % 512);
  return put(Zeros, rest == 512 && padding == PAD_TO_BLOCK ? 0 : rest, error);
}

} // namespace archive
