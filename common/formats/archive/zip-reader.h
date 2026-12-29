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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_ZIP_READER_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_ZIP_READER_H

// Reads ZIP archives, also with Zip64 and data descriptors, and does not
// trust them. open() checks the structure: the end record, the central
// directory and the local header of every entry, which must agree with it.
// Anything wrong there fails. What an archive can have and what a program
// decides about (names used twice, what the names and link targets are,
// methods that are not supported, bytes that no entry covers) is only
// reported: the names are those of the central directory as they are stored.
// The data is read and checked against its size and CRC by read().

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"

namespace archive {

enum ZipType { ZIP_FILE, ZIP_DIRECTORY, ZIP_SYMLINK, ZIP_OTHER };

struct ZipEntry {
  ZipEntry()
      : type(ZIP_FILE), hasMode(false), hasType(false), mode(0), mtime(0),
        size(0), compressedSize(0), dataOffset(0), crc(0), method(0) {}

  std::string name; // as stored; a directory ends with '/'
  ZipType type;
  bool hasMode;
  bool hasType;   // the UNIX mode came with a file type
  uint32_t mode;  // the permission bits (07777) of a UNIX mode
  int64_t mtime;  // seconds since 1970; a DOS time is local time
  uint64_t size;  // of the data after decompression
  uint64_t compressedSize;
  uint64_t dataOffset;
  uint32_t crc;
  uint16_t method;
  // Why the data cannot be read (encrypted, another method); empty if it can.
  std::string unsupported;
};

struct ZipLimits {
  ZipLimits()
      : maxEntries(10000000), maxDirectoryBytes(1ull << 30) {}

  uint64_t maxEntries;
  // Of the central directory, which is read into memory.
  uint64_t maxDirectoryBytes;
};

class ZipReader {
public:
  ZipReader() : source(nullptr) {}

  // The source must outlive the reader. False with the reason in 'error' for
  // an archive that is damaged, has several disks or is over a limit.
  bool open(const Source &source, const ZipLimits &limits, std::string &error);

  // In the order of the central directory.
  const std::vector<ZipEntry> &entries() const { return list; }

  // The bytes that no entry, central directory or end record covers, as
  // texts for messages, such as data in front of the archive.
  const std::vector<std::string> &gaps() const { return uncovered; }

  // Writes the data of an entry to 'output', in pieces. Fails for an
  // unsupported entry, damaged data, a wrong size or CRC and an output that
  // fails. What was written before an error is not taken back.
  bool read(const ZipEntry &entry, compress::Sink &output,
            std::string &error) const;

private:
  struct Raw; // a central header
  bool findDirectory(uint64_t &offset, uint64_t &size, uint64_t &count,
                     uint64_t &end, std::string &error);
  bool parseDirectory(const std::vector<uint8_t> &directory, uint64_t count,
                      const ZipLimits &limits, std::vector<Raw> &raws,
                      std::string &error);
  bool readLocal(const Raw &raw, uint64_t limit, ZipEntry &entry,
                 uint64_t &entryEnd, std::string &error);

  const Source *source;
  std::vector<ZipEntry> list;
  std::vector<std::string> uncovered;
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_ZIP_READER_H
