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

#include "common/formats/archive/zip-writer.h"

#include <algorithm>

#include "common/base/util/civil-time.h"
#include "common/base/util/text.h"
#include "common/formats/compress/zlib.h"

namespace archive {

constexpr size_t ZipWriter::MaxCompressedSize;

namespace {

// Of the ZIP format; 0xffffffff and 0xffff stand for ZIP64.
const uint32_t LocalSignature = 0x04034b50;
const uint32_t CentralSignature = 0x02014b50;
const uint32_t EndSignature = 0x06054b50;
const uint16_t VersionNeeded = 20;
const uint16_t VersionMadeBy = 3 << 8 | 30; // UNIX
const uint16_t NamesAreUTF8 = 0x800;
const uint16_t Stored = 0;
const uint16_t Deflated = 8;
const uint64_t SizeLimit = 0xffffffff;
const size_t EntryLimit = 0xffff;

// The file types of UNIX modes.
const uint32_t Directory = 0040000;
const uint32_t RegularFile = 0100000;
const uint32_t SymbolicLink = 0120000;

const size_t BlockSize = 1024 * 1024;

void put16(std::vector<uint8_t> &out, uint32_t value) {
  out.push_back(static_cast<uint8_t>(value));
  out.push_back(static_cast<uint8_t>(value >> 8));
}

void put32(std::vector<uint8_t> &out, uint32_t value) {
  put16(out, value & 0xffff);
  put16(out, value >> 16);
}

// The date in the upper half and the time in the lower one, with seconds in
// steps of two. Years outside of 1980 to 2107 are clamped.
uint32_t getDosTime(int64_t seconds) {
  util::CivilTime time = util::toCivilTime(seconds);

  if (time.year < 1980)
    time = util::CivilTime{1980, 1, 1, 0, 0, 0};
  else if (time.year > 2107)
    time = util::CivilTime{2107, 12, 31, 23, 59, 58};

  return static_cast<uint32_t>((time.year - 1980) << 25 | time.month << 21 |
                               time.day << 16 | time.hour << 11 |
                               time.minute << 5 | time.second / 2);
}

// The part of an entry that the local header and the central directory have
// in common, from the version needed to the length of the extra field.
void putCommon(std::vector<uint8_t> &out, uint16_t method, uint32_t time,
               uint32_t crc, uint32_t compressedSize, uint32_t size,
               size_t nameSize) {
  put16(out, VersionNeeded);
  put16(out, NamesAreUTF8);
  put16(out, method);
  put32(out, time);
  put32(out, crc);
  put32(out, compressedSize);
  put32(out, size);
  put16(out, static_cast<uint32_t>(nameSize));
  put16(out, 0);
}

} // unnamed namespace

bool ZipWriter::check(const std::string &name, bool directory,
                      std::string &error) {
  if (finished) {
    error = "the ZIP archive is finished";
    return false;
  }

  bool valid = !name.empty() && name.size() < EntryLimit &&
               util::isUTF8(name) && name.find('\0') == std::string::npos &&
               name.find('\\') == std::string::npos;

  for (size_t start = 0; valid && start <= name.size();) {
    const size_t end = std::min(name.find('/', start), name.size());
    const std::string part = name.substr(start, end - start);
    valid = !part.empty() && part != "." && part != "..";

    // The parts above are directories.
    if (valid && end < name.size() && leaves.count(name.substr(0, end))) {
      error = name + ": an entry below a file or link";
      return false;
    }

    start = end + 1;
  }

  if (!valid) {
    error = "invalid name in a ZIP archive: '" + util::escape(name) + "'";
    return false;
  }

  if (entries.size() + 1 >= EntryLimit) {
    error = "too many entries for a ZIP archive";
    return false;
  }

  bool below = false;

  if (!directory) {
    const auto next = names.upper_bound(name + "/");
    below = next != names.end() && next->compare(0, name.size() + 1,
                                                 name + "/") == 0;
  }

  if (below || !names.insert(name).second) {
    error = name + ": the name is used twice in the ZIP archive";
    return false;
  }

  if (!directory)
    leaves.insert(name);

  return true;
}

bool ZipWriter::put(const uint8_t *data, size_t size, std::string &error) {
  if (size > SizeLimit - 1 - offset) {
    error = "the ZIP archive would be 4 GiB or larger";
    return false;
  }

  if (!output.write(data, size)) {
    error = "unable to write the ZIP archive";
    return false;
  }

  offset += size;
  return true;
}

// The local header and the data, which is 'data' or else read from 'source'.
bool ZipWriter::add(Entry &entry, const uint8_t *data, const Source *source,
                    std::string &error) {
  entry.offset = static_cast<uint32_t>(offset);
  std::vector<uint8_t> header;
  put32(header, LocalSignature);
  putCommon(header, entry.method, entry.time, entry.crc, entry.compressedSize,
            entry.size, entry.name.size());
  header.insert(header.end(), entry.name.begin(), entry.name.end());

  if (!put(header.data(), header.size(), error))
    return false;

  if (data) {
    if (!put(data, entry.compressedSize, error))
      return false;
  } else if (source) {
    std::vector<uint8_t> block(BlockSize);
    uint32_t crc = 0;

    for (uint64_t at = 0; at < entry.size; at += BlockSize) {
      const size_t size = static_cast<size_t>(
          std::min<uint64_t>(BlockSize, entry.size - at));

      if (!source->read(at, block.data(), size, error))
        return false;

      crc = compress::crc32(crc, block.data(), size);

      if (!put(block.data(), size, error))
        return false;
    }

    if (crc != entry.crc) {
      error = entry.name + ": the file changed while it was read";
      return false;
    }
  }

  entries.push_back(entry);
  return true;
}

bool ZipWriter::addDirectory(const std::string &name, unsigned mode,
                             int64_t time, std::string &error) {
  if (!check(name, /*directory=*/true, error))
    return false;

  Entry entry = {name + "/", Directory | (mode & 07777), getDosTime(time),
                 0, 0, 0, 0, Stored};
  return add(entry, nullptr, nullptr, error);
}

bool ZipWriter::addSymlink(const std::string &name, const std::string &target,
                           int64_t time, std::string &error) {
  if (target.empty() || target.size() >= EntryLimit) {
    error = name + ": invalid target of a symbolic link";
    return false;
  }

  if (!check(name, /*directory=*/false, error))
    return false;

  const uint8_t *data = reinterpret_cast<const uint8_t *>(target.data());
  const uint32_t size = static_cast<uint32_t>(target.size());
  Entry entry = {name,
                 SymbolicLink | 0755,
                 getDosTime(time),
                 compress::crc32(0, data, size),
                 size,
                 size,
                 0,
                 Stored};
  return add(entry, data, nullptr, error);
}

bool ZipWriter::addFile(const std::string &name, unsigned mode, int64_t time,
                        const Source &source, std::string &error) {
  const uint64_t size = source.size();

  if (size >= SizeLimit) {
    error = name + ": a file of 4 GiB or larger cannot be in a ZIP archive";
    return false;
  }

  if (!check(name, /*directory=*/false, error))
    return false;

  Entry entry = {name,
                 RegularFile | (mode & 07777),
                 getDosTime(time),
                 0,
                 static_cast<uint32_t>(size),
                 static_cast<uint32_t>(size),
                 0,
                 Stored};

  if (size > compressLimit) {
    std::vector<uint8_t> block(BlockSize);

    for (uint64_t at = 0; at < size; at += BlockSize) {
      const size_t length =
          static_cast<size_t>(std::min<uint64_t>(BlockSize, size - at));

      if (!source.read(at, block.data(), length, error))
        return false;

      entry.crc = compress::crc32(entry.crc, block.data(), length);
    }

    return add(entry, nullptr, &source, error);
  }

  std::vector<uint8_t> data(static_cast<size_t>(size));
  std::vector<uint8_t> deflated;

  if (!data.empty() && !source.read(0, data.data(), data.size(), error))
    return false;

  entry.crc = compress::crc32(0, data.data(), data.size());

  if (!data.empty() &&
      !compress::encodeDeflate(6, data.data(), data.size(), deflated, error))
    return false;

  if (!data.empty() && deflated.size() < data.size()) {
    entry.method = Deflated;
    entry.compressedSize = static_cast<uint32_t>(deflated.size());
    return add(entry, deflated.data(), nullptr, error);
  }

  return add(entry, data.data(), nullptr, error);
}

bool ZipWriter::finish(std::string &error) {
  if (finished) {
    error = "the ZIP archive is finished";
    return false;
  }

  finished = true;
  const uint32_t start = static_cast<uint32_t>(offset);

  for (const Entry &entry : entries) {
    std::vector<uint8_t> header;
    put32(header, CentralSignature);
    put16(header, VersionMadeBy);
    putCommon(header, entry.method, entry.time, entry.crc,
              entry.compressedSize, entry.size, entry.name.size());
    put16(header, 0); // comment
    put16(header, 0); // disk
    put16(header, 0); // internal attributes
    // The mode, and for directories the MS-DOS attribute.
    put32(header, entry.mode << 16 |
                      ((entry.mode & 0170000) == Directory ? 0x10 : 0));
    put32(header, entry.offset);
    header.insert(header.end(), entry.name.begin(), entry.name.end());

    if (!put(header.data(), header.size(), error))
      return false;
  }

  std::vector<uint8_t> end;
  put32(end, EndSignature);
  put16(end, 0);
  put16(end, 0);
  put16(end, static_cast<uint32_t>(entries.size()));
  put16(end, static_cast<uint32_t>(entries.size()));
  put32(end, static_cast<uint32_t>(offset - start));
  put32(end, start);
  put16(end, 0); // comment
  return put(end.data(), end.size(), error);
}

} // namespace archive
