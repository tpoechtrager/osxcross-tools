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
// links. Names are relative, with '/' between their parts, without "." and
// "..". A name is used once, and no entry is below a file or a link.
//
// By default the archive is as an .ipa file has it: without ZIP64, so that
// each size and offset is below 4 GiB and there are fewer than 65535 entries,
// with UTF-8 names and times in UTC. A file up to a limit is compressed with
// deflate in memory; a larger one is stored as it is and read in pieces,
// twice.
//
// With ZipOptions::dittoStyle the entries are as Apple's ditto writes them:
// files with data are compressed as they are read, with a data descriptor;
// names are any bytes and only flagged as UTF-8 when they are not ASCII;
// times are local; each file and directory has its times and owner in an
// Info-ZIP UNIX extra field (0x5855); ZIP64 is used where it is needed.
// The field has 32 bits: a time before 1970 is stored signed and one after
// 2038 unsigned, as by Apple's ditto. A time that fits neither has no field,
// so that the DOS time counts.

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"

namespace archive {

struct ZipOptions {
  bool dittoStyle = false;
  int level = 6; // of deflate, 0 to 9

  // The values from which on ZIP64 records are written, for tests.
  uint64_t zip64Size = 0xffffffff;
  size_t zip64Entries = 0xffff;
};

class ZipWriter {
public:
  static constexpr size_t MaxCompressedSize = 64 * 1024 * 1024;

  explicit ZipWriter(compress::Sink &output,
                     size_t compressLimit = MaxCompressedSize)
      : output(output), compressLimit(compressLimit), offset(0),
        finished(false), userId(0), groupId(0) {}

  ZipWriter(compress::Sink &output, const ZipOptions &options)
      : output(output), options(options), compressLimit(MaxCompressedSize),
        offset(0), finished(false), userId(0), groupId(0) {}

  // The owner of the entries that are added from now on (ditto style).
  void setOwner(uint32_t user, uint32_t group) {
    userId = user;
    groupId = group;
  }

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
    uint32_t mode;    // with the file type
    uint32_t dosTime; // the date in the upper half
    uint32_t time;    // seconds since 1970, of the extra field
    bool hasTime;     // 'time' can hold it
    bool zip64Local;  // the local header has the ZIP64 field
    uint32_t crc;
    uint64_t compressedSize;
    uint64_t size;
    uint64_t offset;
    uint16_t method;
    uint16_t flags;
    uint16_t userId;
    uint16_t groupId;
  };

  Entry makeEntry(const std::string &name, uint32_t mode, int64_t time) const;
  bool check(const std::string &name, bool directory, std::string &error);
  bool put(const uint8_t *data, size_t size, std::string &error);
  bool put(const std::vector<uint8_t> &data, std::string &error) {
    return put(data.data(), data.size(), error);
  }
  bool putLocalHeader(Entry &entry, bool zip64, std::string &error);
  bool addStreamed(Entry &entry, const Source &data, std::string &error);
  bool putCentral(const Entry &entry, std::string &error);
  bool putEnd(uint64_t start, std::string &error);
  bool add(Entry &entry, const uint8_t *data, const Source *source,
           std::string &error);

  compress::Sink &output;
  ZipOptions options;
  size_t compressLimit;
  uint64_t offset;
  bool finished;
  uint32_t userId;
  uint32_t groupId;
  std::vector<Entry> entries;
  std::set<std::string> names;
  std::set<std::string> leaves; // names that nothing can be below
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_ZIP_WRITER_H
