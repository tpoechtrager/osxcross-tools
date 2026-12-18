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

#include "common/formats/archive/tar.h"

#include <algorithm>
#include <cstring>

namespace archive {

namespace {

const size_t BlockSize = 512;

// The largest values of the octal fields of the header: 7 digits for the 8
// byte fields and 11 for the 12 byte ones.
const uint64_t MaxOctal7 = 07777777;
const uint64_t MaxOctal11 = 077777777777;

// Fixed offsets in the header. The device numbers (at 329 and 337) are left
// at zero, as GNU tar does for files that are not devices.
const size_t NameAt = 0, ModeAt = 100, UidAt = 108, GidAt = 116, SizeAt = 124,
             MtimeAt = 136, ChecksumAt = 148, TypeAt = 156, LinkAt = 157,
             MagicAt = 257, VersionAt = 263, UserAt = 265, GroupAt = 297,
             PrefixAt = 345;

void putOctal(uint8_t *field, size_t width, uint64_t value) {
  // Leading zeros and a NUL at the end, as most writers do.
  for (size_t i = width - 1; i-- > 0;) {
    field[i] = static_cast<uint8_t>('0' + (value & 7));
    value >>= 3;
  }

  field[width - 1] = 0;
}

void putString(uint8_t *field, size_t width, const std::string &text) {
  memcpy(field, text.data(), std::min(width, text.size()));
}

// Splits a path that does not fit into the name into the prefix and the
// name, at a '/'. Returns false if that is not possible.
bool splitPath(const std::string &path, std::string &prefix,
               std::string &name) {
  // The name is at most 100 bytes, so the split is at the first '/' that
  // leaves such a name; the prefix then has to fit into 155 bytes.
  for (size_t i = path.size() > 101 ? path.size() - 101 : 0;
       i < path.size(); i++) {
    if (path[i] == '/' && i > 0 && i + 1 < path.size() &&
        path.size() - i - 1 <= 100) {
      if (i > 155)
        return false;

      prefix = path.substr(0, i);
      name = path.substr(i + 1);
      return true;
    }
  }

  return false;
}

// "<length> <key>=<value>\n", where the length counts the whole record,
// the digits of the length included.
void appendRecord(std::string &out, const std::string &key,
                  const std::string &value) {
  size_t body = 1 + key.size() + 1 + value.size() + 1; // " k=v\n"
  size_t digits = 1;

  while (std::to_string(body + digits).size() != digits)
    digits++;

  out += std::to_string(body + digits) + " " + key + "=" + value + "\n";
}

void fillChecksum(uint8_t *header) {
  memset(header + ChecksumAt, ' ', 8);
  unsigned sum = 0;

  for (size_t i = 0; i < BlockSize; i++)
    sum += header[i];

  // Six digits, a NUL and a space.
  putOctal(header + ChecksumAt, 7, sum);
  header[ChecksumAt + 7] = ' ';
}

void initHeader(uint8_t *header) {
  memset(header, 0, BlockSize);
  memcpy(header + MagicAt, "ustar", 6);
  header[VersionAt] = '0';
  header[VersionAt + 1] = '0';
}

} // unnamed namespace

TarWriter::TarWriter(compress::Sink &sink)
    : sink(sink), inEntry(false), finished(false), failed(false), dataLeft(0),
      entrySize(0), written(0), entries(0) {}

bool TarWriter::put(const uint8_t *data, size_t size, std::string &error) {
  if (size == 0)
    return true;

  if (!sink.write(data, size)) {
    failed = true;
    error = "cannot write the tar data";
    return false;
  }

  written += size;
  return true;
}

bool TarWriter::begin(const TarEntry &entry, std::string &error) {
  if (failed || finished || inEntry) {
    error = "the tar writer cannot start an entry now";
    return false;
  }

  std::string path = entry.path;

  if (path.empty() || path[0] == '/' ||
      path.find('\0') != std::string::npos ||
      entry.link.find('\0') != std::string::npos ||
      entry.user.find('\0') != std::string::npos ||
      entry.group.find('\0') != std::string::npos) {
    error = "invalid path in a tar entry: '" + path + "'";
    return false;
  }

  if ((entry.type == TarEntry::SYMLINK || entry.type == TarEntry::HARDLINK) &&
      entry.link.empty()) {
    error = "a tar link without a target: '" + path + "'";
    return false;
  }

  if (entry.type == TarEntry::DIRECTORY && path[path.size() - 1] != '/')
    path += '/';

  uint64_t size = entry.type == TarEntry::FILE ? entry.size : 0;
  std::string pax;
  uint8_t header[BlockSize];
  initHeader(header);

  // The path.
  std::string prefix, name;

  if (path.size() <= 100) {
    name = path;
  } else if (!splitPath(path, prefix, name)) {
    appendRecord(pax, "path", path);
    name = path.substr(0, 100);
  }

  putString(header + NameAt, 100, name);
  putString(header + PrefixAt, 155, prefix);

  // The link.
  if (!entry.link.empty()) {
    if (entry.link.size() > 100)
      appendRecord(pax, "linkpath", entry.link);

    putString(header + LinkAt, 100, entry.link);
  }

  // The numbers.
  putOctal(header + ModeAt, 8, entry.mode & 07777);

  if (size > MaxOctal11)
    appendRecord(pax, "size", std::to_string(size));
  else
    putOctal(header + SizeAt, 12, size);

  if (entry.uid > MaxOctal7)
    appendRecord(pax, "uid", std::to_string(entry.uid));
  else
    putOctal(header + UidAt, 8, entry.uid);

  if (entry.gid > MaxOctal7)
    appendRecord(pax, "gid", std::to_string(entry.gid));
  else
    putOctal(header + GidAt, 8, entry.gid);

  if (entry.user.size() > 31)
    appendRecord(pax, "uname", entry.user);

  if (entry.group.size() > 31)
    appendRecord(pax, "gname", entry.group);

  putString(header + UserAt, 31, entry.user);
  putString(header + GroupAt, 31, entry.group);

  if (entry.mtime < 0 || static_cast<uint64_t>(entry.mtime) > MaxOctal11)
    appendRecord(pax, "mtime", std::to_string(entry.mtime));
  else
    putOctal(header + MtimeAt, 12, static_cast<uint64_t>(entry.mtime));

  switch (entry.type) {
  case TarEntry::FILE:
    header[TypeAt] = '0';
    break;
  case TarEntry::DIRECTORY:
    header[TypeAt] = '5';
    break;
  case TarEntry::SYMLINK:
    header[TypeAt] = '2';
    break;
  case TarEntry::HARDLINK:
    header[TypeAt] = '1';
    break;
  }

  fillChecksum(header);

  if (!pax.empty()) {
    uint8_t extended[BlockSize];
    initHeader(extended);
    std::string base = path;

    if (!base.empty() && base[base.size() - 1] == '/')
      base.resize(base.size() - 1);

    size_t slash = base.rfind('/');

    if (slash != std::string::npos)
      base = base.substr(slash + 1);

    putString(extended + NameAt, 100, "PaxHeader/" + base.substr(0, 85));
    putOctal(extended + ModeAt, 8, 0644);
    putOctal(extended + UidAt, 8, 0);
    putOctal(extended + GidAt, 8, 0);
    putOctal(extended + SizeAt, 12, pax.size());
    putOctal(extended + MtimeAt, 12,
             entry.mtime < 0 || static_cast<uint64_t>(entry.mtime) > MaxOctal11
                 ? 0
                 : static_cast<uint64_t>(entry.mtime));
    extended[TypeAt] = 'x';
    fillChecksum(extended);

    if (!put(extended, BlockSize, error) ||
        !put(reinterpret_cast<const uint8_t *>(pax.data()), pax.size(),
             error))
      return false;

    static const uint8_t Zeros[BlockSize] = {0};
    size_t padding = (BlockSize - pax.size() % BlockSize) % BlockSize;

    if (!put(Zeros, padding, error))
      return false;
  }

  if (!put(header, BlockSize, error))
    return false;

  inEntry = true;
  entries++;
  dataLeft = size;
  entrySize = size;
  return true;
}

bool TarWriter::write(const uint8_t *data, size_t size, std::string &error) {
  if (failed || !inEntry) {
    error = "the tar writer has no file to write data to";
    return false;
  }

  if (size > dataLeft) {
    error = "more data than the size of the tar entry";
    return false;
  }

  if (!put(data, size, error))
    return false;

  dataLeft -= size;
  return true;
}

bool TarWriter::end(std::string &error) {
  if (failed || !inEntry) {
    error = "the tar writer has no entry to end";
    return false;
  }

  if (dataLeft != 0) {
    error = "less data than the size of the tar entry";
    return false;
  }

  static const uint8_t Zeros[BlockSize] = {0};
  size_t padding = static_cast<size_t>((BlockSize - entrySize % BlockSize) %
                                       BlockSize);
  inEntry = false;
  return put(Zeros, padding, error);
}

bool TarWriter::finish(std::string &error) {
  if (failed || finished || inEntry) {
    error = "the tar writer cannot finish now";
    return false;
  }

  static const uint8_t Zeros[2 * BlockSize] = {0};
  finished = true;
  return put(Zeros, sizeof(Zeros), error);
}

} // namespace archive
