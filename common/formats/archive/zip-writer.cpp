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

#include "common/base/platform/platform.h"
#include "common/base/util/civil-time.h"
#include "common/base/util/text.h"
#include "common/formats/archive/zip-format.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/zlib.h"

namespace archive {

constexpr size_t ZipWriter::MaxCompressedSize;

using namespace zip;

namespace {

const uint16_t VersionStored = 10;
const uint16_t VersionDeflated = 20;
const uint16_t VersionZip64 = 45;
const uint16_t VersionMadeBy = HostUnix << 8 | 30;
const uint16_t DittoVersionMadeBy = HostUnix << 8 | 21;
const uint32_t DittoAttributes = 0x4000; // below the mode

const size_t BlockSize = 1024 * 1024;

void put16(std::vector<uint8_t> &out, uint32_t value) {
  out.push_back(static_cast<uint8_t>(value));
  out.push_back(static_cast<uint8_t>(value >> 8));
}

void put32(std::vector<uint8_t> &out, uint32_t value) {
  put16(out, value & 0xffff);
  put16(out, value >> 16);
}

void put64(std::vector<uint8_t> &out, uint64_t value) {
  put32(out, static_cast<uint32_t>(value));
  put32(out, static_cast<uint32_t>(value >> 32));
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

// The local time as ditto stores it: odd seconds are rounded up, and years
// outside of 1980 to 2107 give 1980-01-01.
uint32_t getLocalDosTime(int64_t seconds) {
  const uint32_t first = 1 << 21 | 1 << 16; // 1980-01-01 00:00:00
  platform::LocalTime time;

  if (!platform::getLocalTime(seconds + (seconds & 1), time) ||
      time.year < 1980 || time.year > 2107)
    return first;

  return static_cast<uint32_t>((time.year - 1980) << 25 | time.month << 21 |
                               time.day << 16 | time.hour << 11 |
                               time.minute << 5 | time.second / 2);
}

bool isAscii(const std::string &text) {
  return std::all_of(text.begin(), text.end(), [](char c) {
    return static_cast<unsigned char>(c) < 0x80;
  });
}

// The part of an entry that the local header and the central directory have
// in common, from the version needed to the length of the extra field.
void putCommon(std::vector<uint8_t> &out, uint16_t version, uint16_t flags,
               uint16_t method, uint32_t time, uint32_t crc,
               uint32_t compressedSize, uint32_t size, size_t nameSize,
               size_t extraSize) {
  put16(out, version);
  put16(out, flags);
  put16(out, method);
  put32(out, time);
  put32(out, crc);
  put32(out, compressedSize);
  put32(out, size);
  put16(out, static_cast<uint32_t>(nameSize));
  put16(out, static_cast<uint32_t>(extraSize));
}

} // unnamed namespace

ZipWriter::Entry ZipWriter::makeEntry(const std::string &name, uint32_t mode,
                                      int64_t time) const {
  Entry entry = Entry();
  entry.name = name;
  entry.mode = mode;
  entry.method = MethodStored;

  if (!options.dittoStyle) {
    entry.dosTime = getDosTime(time);
    entry.flags = FlagUTF8;
    return entry;
  }

  entry.dosTime = getLocalDosTime(time);
  entry.time = static_cast<uint32_t>(time);
  entry.hasTime = time >= INT32_MIN && time <= static_cast<int64_t>(Max32);
  entry.userId = static_cast<uint16_t>(userId);
  entry.groupId = static_cast<uint16_t>(groupId);
  entry.flags = !isAscii(name) && util::isUTF8(name) ? FlagUTF8 : 0;
  return entry;
}

bool ZipWriter::check(const std::string &name, bool directory,
                      std::string &error) {
  if (finished) {
    error = "the ZIP archive is finished";
    return false;
  }

  bool valid = !name.empty() && name.size() < Max16 - 1 &&
               name.find('\0') == std::string::npos &&
               (options.dittoStyle || (util::isUTF8(name) &&
                                       name.find('\\') == std::string::npos));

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

  if (!options.dittoStyle && entries.size() + 1 >= Max16) {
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
  if (!options.dittoStyle && size > Max32 - 1 - offset) {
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

// Writes the local header at the current offset. With a data descriptor the
// CRC and the sizes are zero; with 'zip64' they are in an extra field.
bool ZipWriter::putLocalHeader(Entry &entry, bool zip64, std::string &error) {
  entry.offset = offset;
  entry.zip64Local = zip64;
  const bool descriptor = (entry.flags & FlagDescriptor) != 0;
  std::vector<uint8_t> extra;

  if (options.dittoStyle && entry.hasTime &&
      (entry.mode & TypeMask) != TypeSymlink) {
    put16(extra, ExtraUnixOld);
    put16(extra, 12);
    put32(extra, entry.time); // accessed
    put32(extra, entry.time); // modified
    put16(extra, entry.userId);
    put16(extra, entry.groupId);
  }

  if (zip64) {
    put16(extra, ExtraZip64);
    put16(extra, 16);
    put64(extra, 0);
    put64(extra, 0);
  }

  uint16_t version = VersionDeflated;

  if (zip64)
    version = VersionZip64;
  else if (options.dittoStyle && entry.method == MethodStored)
    version = VersionStored;

  std::vector<uint8_t> header;
  put32(header, LocalSignature);
  putCommon(header, version, entry.flags, entry.method, entry.dosTime,
            descriptor ? 0 : entry.crc,
            zip64 ? Max32
                  : descriptor ? 0
                               : static_cast<uint32_t>(entry.compressedSize),
            zip64 ? Max32
                  : descriptor ? 0 : static_cast<uint32_t>(entry.size),
            entry.name.size(), extra.size());
  header.insert(header.end(), entry.name.begin(), entry.name.end());
  header.insert(header.end(), extra.begin(), extra.end());
  return put(header, error);
}

// The local header and the data, which is 'data' or else read from 'source'.
bool ZipWriter::add(Entry &entry, const uint8_t *data, const Source *source,
                    std::string &error) {
  if (!putLocalHeader(entry, /*zip64=*/false, error))
    return false;

  if (data) {
    if (!put(data, static_cast<size_t>(entry.compressedSize), error))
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

// Compresses the data while it is read, and writes the CRC and the sizes
// after it.
bool ZipWriter::addStreamed(Entry &entry, const Source &source,
                            std::string &error) {
  entry.method = MethodDeflated;
  entry.flags |= FlagDescriptor;
  // Data that does not compress grows by less than this.
  const bool zip64 =
      entry.size >= options.zip64Size ||
      entry.size / 1024 + 1024 >= options.zip64Size - entry.size;

  if (!putLocalHeader(entry, zip64, error))
    return false;

  struct Counted : compress::Sink {
    Counted(ZipWriter &zip, std::string &error) : zip(zip), error(error) {}
    bool write(const uint8_t *data, size_t size) override {
      return zip.put(data, size, error);
    }
    ZipWriter &zip;
    std::string &error;
  };

  std::string writeError;
  Counted written(*this, writeError);
  compress::DeflateStream deflate(options.level, written);
  std::vector<uint8_t> block(BlockSize);

  for (uint64_t at = 0; at < entry.size; at += BlockSize) {
    const size_t size =
        static_cast<size_t>(std::min<uint64_t>(BlockSize, entry.size - at));

    if (!source.read(at, block.data(), size, error))
      return false;

    if (!deflate.write(block.data(), size))
      break; // finish() says why
  }

  if (!deflate.finish(error)) {
    if (!writeError.empty())
      error = writeError;

    return false;
  }

  entry.crc = deflate.getCrc();
  entry.compressedSize = deflate.getCompressedSize();
  std::vector<uint8_t> descriptor;
  put32(descriptor, DescriptorSignature);
  put32(descriptor, entry.crc);

  if (zip64) {
    put64(descriptor, entry.compressedSize);
    put64(descriptor, entry.size);
  } else {
    put32(descriptor, static_cast<uint32_t>(entry.compressedSize));
    put32(descriptor, static_cast<uint32_t>(entry.size));
  }

  if (!put(descriptor, error))
    return false;

  entries.push_back(entry);
  return true;
}

bool ZipWriter::addDirectory(const std::string &name, unsigned mode,
                             int64_t time, std::string &error) {
  if (!check(name, /*directory=*/true, error))
    return false;

  Entry entry =
      makeEntry(name + "/", TypeDirectory | (mode & 07777), time);
  return add(entry, nullptr, nullptr, error);
}

bool ZipWriter::addSymlink(const std::string &name, const std::string &target,
                           int64_t time, std::string &error) {
  if (target.empty() || target.size() >= Max16) {
    error = name + ": invalid target of a symbolic link";
    return false;
  }

  if (!check(name, /*directory=*/false, error))
    return false;

  const uint8_t *data = reinterpret_cast<const uint8_t *>(target.data());
  const uint32_t size = static_cast<uint32_t>(target.size());
  Entry entry = makeEntry(name, TypeSymlink | 0755, time);
  entry.crc = compress::crc32(0, data, size);
  entry.compressedSize = size;
  entry.size = size;
  return add(entry, data, nullptr, error);
}

bool ZipWriter::addFile(const std::string &name, unsigned mode, int64_t time,
                        const Source &source, std::string &error) {
  const uint64_t size = source.size();

  if (!options.dittoStyle && size >= Max32) {
    error = name + ": a file of 4 GiB or larger cannot be in a ZIP archive";
    return false;
  }

  if (!check(name, /*directory=*/false, error))
    return false;

  Entry entry = makeEntry(name, TypeRegular | (mode & 07777), time);
  entry.compressedSize = size;
  entry.size = size;

  if (options.dittoStyle)
    return size == 0 ? add(entry, nullptr, nullptr, error)
                     : addStreamed(entry, source, error);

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
    entry.method = MethodDeflated;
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
  const uint64_t start = offset;

  for (const Entry &entry : entries) {
    if (!putCentral(entry, error))
      return false;
  }

  return putEnd(start, error);
}

bool ZipWriter::putCentral(const Entry &entry, std::string &error) {
  // The values that do not fit are in the Zip64 extra field, in this order.
  std::vector<uint8_t> large;
  const auto field = [this, &large](uint64_t value) -> uint32_t {
    if (!options.dittoStyle || value < options.zip64Size)
      return static_cast<uint32_t>(value);

    put64(large, value);
    return Max32;
  };
  const uint32_t size = field(entry.size);
  const uint32_t compressedSize = field(entry.compressedSize);
  const uint32_t position = field(entry.offset);
  std::vector<uint8_t> extra;

  if (options.dittoStyle && entry.hasTime &&
      (entry.mode & TypeMask) != TypeSymlink) {
    put16(extra, ExtraUnixOld);
    put16(extra, 8);
    put32(extra, entry.time); // accessed
    put32(extra, entry.time); // modified
  }

  uint16_t version = VersionDeflated;

  if (!large.empty()) {
    put16(extra, ExtraZip64);
    put16(extra, static_cast<uint32_t>(large.size()));
    extra.insert(extra.end(), large.begin(), large.end());
    version = VersionZip64;
  } else if (entry.zip64Local) {
    // The sizes were not known to fit when the data began.
    version = VersionZip64;
  } else if (options.dittoStyle && entry.method == MethodStored) {
    version = VersionStored;
  }

  uint32_t attributes = entry.mode << 16;

  if (options.dittoStyle)
    attributes |= DittoAttributes;
  else if ((entry.mode & TypeMask) == TypeDirectory)
    attributes |= 0x10; // the MS-DOS attribute

  std::vector<uint8_t> header;
  put32(header, CentralSignature);
  put16(header, options.dittoStyle ? DittoVersionMadeBy : VersionMadeBy);
  putCommon(header, version, entry.flags, entry.method, entry.dosTime,
            entry.crc, compressedSize, size, entry.name.size(), extra.size());
  put16(header, 0); // comment
  put16(header, 0); // disk
  put16(header, 0); // internal attributes
  put32(header, attributes);
  put32(header, position);
  header.insert(header.end(), entry.name.begin(), entry.name.end());
  header.insert(header.end(), extra.begin(), extra.end());
  return put(header, error);
}

// The end record, after the Zip64 records if a value does not fit in it.
bool ZipWriter::putEnd(uint64_t start, std::string &error) {
  const uint64_t size = offset - start;
  const uint64_t count = entries.size();
  const bool large =
      options.dittoStyle &&
      (count >= options.zip64Entries || size >= options.zip64Size ||
       start >= options.zip64Size);
  std::vector<uint8_t> end;

  if (large) {
    const uint64_t record = offset;
    put32(end, Zip64EndSignature);
    put64(end, Zip64EndSize - 12);
    put16(end, DittoVersionMadeBy);
    put16(end, VersionZip64);
    put32(end, 0); // this disk
    put32(end, 0); // the disk of the directory
    put64(end, count);
    put64(end, count);
    put64(end, size);
    put64(end, start);
    put32(end, Zip64LocatorSignature);
    put32(end, 0); // the disk of the record
    put64(end, record);
    put32(end, 1); // disks
  }

  const bool manyEntries = large && count >= options.zip64Entries;
  put32(end, EndSignature);
  put16(end, 0);
  put16(end, 0);
  put16(end, manyEntries ? Max16 : static_cast<uint32_t>(count));
  put16(end, manyEntries ? Max16 : static_cast<uint32_t>(count));
  put32(end, large && size >= options.zip64Size
                 ? Max32
                 : static_cast<uint32_t>(size));
  put32(end, large && start >= options.zip64Size
                 ? Max32
                 : static_cast<uint32_t>(start));
  put16(end, 0); // comment
  return put(end, error);
}

} // namespace archive
