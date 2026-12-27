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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_ZIP_WRITER_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_ZIP_WRITER_H

// Writes ZIP archives (PKWARE's APPNOTE.TXT) with UNIX modes and symbolic
// links, as an .ipa file has them: without ZIP64, so that each size and
// offset is below 4 GiB and there are fewer than 65535 entries. Names are
// UTF-8 and relative, with '/' between their parts, without "." and "..".
// A name is used once, and no entry is below a file or a link. Times are
// stored in UTC. A file up to a limit is compressed with deflate in memory;
// a larger one is stored as it is and read in pieces, twice.

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"

namespace archive {

class ZipWriter {
public:
  static constexpr size_t MaxCompressedSize = 64 * 1024 * 1024;

  explicit ZipWriter(compress::Sink &output,
                     size_t compressLimit = MaxCompressedSize)
      : output(output), compressLimit(compressLimit), offset(0),
        finished(false) {}

  // 'mode' has the permission bits (07777), 'time' the seconds since 1970.
  // They fail with the reason in 'error', after which the archive is not
  // usable.
  bool addDirectory(const std::string &name, unsigned mode, int64_t time,
                    std::string &error);
  bool addFile(const std::string &name, unsigned mode, int64_t time,
               const Source &data, std::string &error);
  bool addSymlink(const std::string &name, const std::string &target,
                  int64_t time, std::string &error);

  // Writes the central directory. Nothing can be added after it.
  bool finish(std::string &error);

private:
  struct Entry {
    std::string name;
    uint32_t mode; // with the file type
    uint32_t time; // in the format of MS-DOS
    uint32_t crc;
    uint32_t compressedSize;
    uint32_t size;
    uint32_t offset;
    uint16_t method;
  };

  bool check(const std::string &name, bool directory, std::string &error);
  bool put(const uint8_t *data, size_t size, std::string &error);
  bool add(Entry &entry, const uint8_t *data, const Source *source,
           std::string &error);

  compress::Sink &output;
  size_t compressLimit;
  uint64_t offset;
  bool finished;
  std::vector<Entry> entries;
  std::set<std::string> names;
  std::set<std::string> leaves; // names that nothing can be below
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_ZIP_WRITER_H
