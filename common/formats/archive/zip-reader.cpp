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

#include "common/formats/archive/zip-reader.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <utility>

#include "common/base/util/bytes.h"
#include "common/formats/archive/zip-format.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/zlib.h"

namespace archive {

using namespace zip;

namespace {

const size_t BlockSize = 64 * 1024;

bool damaged(std::string &error, const std::string &what) {
  error = "damaged ZIP archive: " + what;
  return false;
}

// The data of one extra field, or null.
const uint8_t *findExtra(const uint8_t *extra, size_t length, uint16_t id,
                         size_t &size) {
  for (size_t at = 0; at + 4 <= length;) {
    const uint16_t found = util::readLE16(extra + at);
    const size_t count = util::readLE16(extra + at + 2);

    if (count > length - at - 4)
      return nullptr;

    if (found == id) {
      size = count;
      return extra + at + 4;
    }

    at += 4 + count;
  }

  return nullptr;
}

// Replaces the fields that are all ones by those of the Zip64 extra field,
// which has them in this order and only these. 'disk' may be null.
bool readZip64(const uint8_t *extra, size_t length, uint64_t *const *fields,
               size_t count) {
  size_t size = 0;
  bool needed = false;

  for (size_t i = 0; i < count; i++)
    needed = needed || *fields[i] == Max32;

  if (!needed)
    return true;

  const uint8_t *data = findExtra(extra, length, ExtraZip64, size);

  if (data == nullptr)
    return false;

  size_t at = 0;

  for (size_t i = 0; i < count; i++) {
    if (*fields[i] != Max32)
      continue;

    if (size - at < 8)
      return false;

    *fields[i] = util::readLE64(data + at);
    at += 8;
  }

  return true;
}

// The time of a DOS date and time in the local time zone.
int64_t fromDosTime(uint16_t date, uint16_t time) {
  struct tm parts;
  memset(&parts, 0, sizeof(parts));
  parts.tm_year = (date >> 9) + 80;
  parts.tm_mon = std::max(((date >> 5) & 15) - 1, 0);
  parts.tm_mday = std::max(date & 31, 1);
  parts.tm_hour = time >> 11;
  parts.tm_min = (time >> 5) & 63;
  parts.tm_sec = (time & 31) * 2;
  parts.tm_isdst = -1;
  const time_t seconds = mktime(&parts);
  return seconds == static_cast<time_t>(-1) ? 0
                                            : static_cast<int64_t>(seconds);
}

int64_t signed32(const uint8_t *p) {
  return static_cast<int32_t>(util::readLE32(p));
}

} // unnamed namespace

struct ZipReader::Raw {
  std::string name;
  uint16_t flags;
  uint16_t method;
  uint32_t crc;
  uint64_t compressedSize;
  uint64_t size;
  uint64_t offset;
};

// Finds the central directory through the end record at the end of the
// archive, and the Zip64 records before it. 'end' is where the directory
// ends.
bool ZipReader::findDirectory(uint64_t &offset, uint64_t &size,
                              uint64_t &count, uint64_t &end,
                              std::string &error) {
  const uint64_t total = source->size();
  const size_t tail = static_cast<size_t>(
      std::min<uint64_t>(total, EndSize + Max16));
  std::vector<uint8_t> bytes(tail);

  if (tail < EndSize)
    return damaged(error, "no end record");

  if (!source->read(total - tail, bytes.data(), tail, error))
    return false;

  size_t found = tail;

  for (size_t at = tail - EndSize + 1; at-- > 0;) {
    if (util::readLE32(bytes.data() + at) != EndSignature ||
        util::readLE16(bytes.data() + at + 20) != tail - at - EndSize)
      continue;

    if (found != tail)
      return damaged(error, "two end records");

    found = at;
  }

  if (found == tail)
    return damaged(error, "no end record");

  const uint8_t *record = bytes.data() + found;
  const uint64_t position = total - tail + found;
  uint64_t disk = util::readLE16(record + 4);
  uint64_t directoryDisk = util::readLE16(record + 6);
  uint64_t onDisk = util::readLE16(record + 8);
  count = util::readLE16(record + 10);
  size = util::readLE32(record + 12);
  offset = util::readLE32(record + 16);
  end = position;

  const bool needs64 = disk == Max16 || directoryDisk == Max16 ||
                       onDisk == Max16 || count == Max16 || size == Max32 ||
                       offset == Max32;
  uint8_t locator[Zip64LocatorSize];
  bool has64 = false;

  if (position >= Zip64LocatorSize) {
    if (!source->read(position - Zip64LocatorSize, locator, sizeof(locator),
                      error))
      return false;

    has64 = util::readLE32(locator) == Zip64LocatorSignature;
  }

  if (needs64 && !has64)
    return damaged(error, "Zip64 end record is missing");

  if (has64) {
    const uint64_t at = util::readLE64(locator + 8);
    uint8_t record64[Zip64EndSize];

    if (util::readLE32(locator + 4) != 0 || util::readLE32(locator + 16) > 1) {
      error = "ZIP archives of several disks are not supported";
      return false;
    }

    if (at > position - Zip64LocatorSize ||
        position - Zip64LocatorSize - at < Zip64EndSize)
      return damaged(error, "bad Zip64 locator");

    if (!source->read(at, record64, sizeof(record64), error))
      return false;

    if (util::readLE32(record64) != Zip64EndSignature ||
        util::readLE64(record64 + 4) !=
            position - Zip64LocatorSize - at - 12)
      return damaged(error, "bad Zip64 end record");

    const uint64_t disk64 = util::readLE32(record64 + 16);
    const uint64_t directoryDisk64 = util::readLE32(record64 + 20);
    const uint64_t onDisk64 = util::readLE64(record64 + 24);
    const uint64_t count64 = util::readLE64(record64 + 32);
    const uint64_t size64 = util::readLE64(record64 + 40);
    const uint64_t offset64 = util::readLE64(record64 + 48);

    // The fields that are not all ones must agree.
    if ((disk != Max16 && disk != disk64) ||
        (directoryDisk != Max16 && directoryDisk != directoryDisk64) ||
        (onDisk != Max16 && onDisk != onDisk64) ||
        (count != Max16 && count != count64) ||
        (size != Max32 && size != size64) ||
        (offset != Max32 && offset != offset64))
      return damaged(error, "the Zip64 end record disagrees with the end "
                            "record");

    disk = disk64;
    directoryDisk = directoryDisk64;
    onDisk = onDisk64;
    count = count64;
    size = size64;
    offset = offset64;
    end = at;
  }

  if (disk != 0 || directoryDisk != 0 || onDisk != count) {
    error = "ZIP archives of several disks are not supported";
    return false;
  }

  if (size > end || offset != end - size)
    return damaged(error, size <= end && offset < end - size
                              ? "data in front of the archive"
                              : "the central directory is not where the end "
                                "record says");

  return true;
}

bool ZipReader::parseDirectory(const std::vector<uint8_t> &directory,
                               uint64_t count, const ZipLimits &limits,
                               std::vector<Raw> &raws, std::string &error) {
  size_t at = 0;

  while (at < directory.size()) {
    if (directory.size() - at < CentralSize ||
        util::readLE32(&directory[at]) != CentralSignature)
      return damaged(error, "bad central directory");

    const uint8_t *header = &directory[at];
    const unsigned host = header[5];
    const size_t nameSize = util::readLE16(header + 28);
    const size_t extraSize = util::readLE16(header + 30);
    const size_t commentSize = util::readLE16(header + 32);

    if (directory.size() - at - CentralSize <
        nameSize + extraSize + commentSize)
      return damaged(error, "bad central directory");

    if (raws.size() >= limits.maxEntries) {
      error = "the ZIP archive has more than " +
              std::to_string(limits.maxEntries) + " entries";
      return false;
    }

    const uint8_t *name = header + CentralSize;
    const uint8_t *extra = name + nameSize;
    Raw raw;
    raw.name.assign(reinterpret_cast<const char *>(name), nameSize);
    raw.flags = util::readLE16(header + 8);
    raw.method = util::readLE16(header + 10);
    raw.crc = util::readLE32(header + 16);
    raw.compressedSize = util::readLE32(header + 20);
    raw.size = util::readLE32(header + 24);
    raw.offset = util::readLE32(header + 42);

    if (raw.name.find('\0') != std::string::npos)
      return damaged(error, "a name with a NUL byte");

    if (util::readLE16(header + 34) != 0 &&
        util::readLE16(header + 34) != Max16) {
      error = "ZIP archives of several disks are not supported";
      return false;
    }

    uint64_t *const fields[] = {&raw.size, &raw.compressedSize, &raw.offset};

    if (!readZip64(extra, extraSize, fields, 3))
      return damaged(error, raw.name + ": Zip64 fields are missing");

    ZipEntry entry;
    entry.name = raw.name;
    entry.method = raw.method;
    entry.crc = raw.crc;
    entry.size = raw.size;
    entry.compressedSize = raw.compressedSize;

    const uint32_t attributes = util::readLE32(header + 38);
    const uint32_t mode =
        host == HostUnix || host == HostDarwin ? attributes >> 16 : 0;
    const bool slash = !raw.name.empty() && raw.name.back() == '/';

    if (mode != 0) {
      entry.hasMode = true;
      entry.mode = mode & 07777;
      entry.hasType = (mode & TypeMask) != 0;
    }

    switch (mode & TypeMask) {
    case 0:
    case TypeRegular:
      entry.type = slash ? ZIP_DIRECTORY : ZIP_FILE;
      break;
    case TypeDirectory:
      entry.type = ZIP_DIRECTORY;
      break;
    case TypeSymlink:
      entry.type = ZIP_SYMLINK;
      break;
    default:
      entry.type = ZIP_OTHER;
      break;
    }

    // MS-DOS says that it is a directory.
    if (mode == 0 && (attributes & 0x10) != 0)
      entry.type = ZIP_DIRECTORY;

    // The fields have 32 bits, which Apple's tool takes as unsigned. A DOS
    // year of 2038 or later says that it is right for a value with the top
    // bit; any other such value is a time before 1970.
    const bool late = (util::readLE16(header + 14) >> 9) + 1980 >= 2038;
    const auto unixTime = [late](const uint8_t *p) -> int64_t {
      return late ? static_cast<int64_t>(util::readLE32(p)) : signed32(p);
    };

    size_t fieldSize = 0;
    const uint8_t *field =
        findExtra(extra, extraSize, ExtraTimestamp, fieldSize);

    if (field != nullptr && fieldSize >= 5 && (field[0] & 1) != 0) {
      entry.mtime = unixTime(field + 1);
    } else if ((field = findExtra(extra, extraSize, ExtraUnixOld,
                                  fieldSize)) != nullptr &&
               fieldSize >= 8) {
      entry.mtime = unixTime(field + 4);
    } else {
      entry.mtime = fromDosTime(util::readLE16(header + 14),
                                util::readLE16(header + 12));
    }

    if ((raw.flags & (FlagEncrypted | FlagStrongEncryption)) != 0 ||
        raw.method == MethodAes)
      entry.unsupported = "encrypted";
    else if (raw.method != MethodStored && raw.method != MethodDeflated)
      entry.unsupported = "unknown compression method " +
                          std::to_string(raw.method);
    else if (entry.type == ZIP_DIRECTORY && entry.size != 0)
      return damaged(error, raw.name + ": a directory with data");

    list.push_back(std::move(entry));
    raws.push_back(std::move(raw));
    at += CentralSize + nameSize + extraSize + commentSize;
  }

  // Without Zip64 the number has only 16 bits.
  if (raws.size() != count)
    return damaged(error,
                   raws.size() > count && raws.size() % 0x10000 == count
                       ? "more than 65535 entries without Zip64; pack it "
                         "again with Zip64"
                       : "the number of entries is wrong");

  return true;
}

// Checks the local header of an entry and finds where its data and its data
// descriptor end. 'limit' is the offset of the next entry or of the central
// directory.
bool ZipReader::readLocal(const Raw &raw, uint64_t limit, ZipEntry &entry,
                          uint64_t &entryEnd, std::string &error) {
  uint8_t header[LocalSize];
  const std::string where = raw.name;

  if (raw.offset > limit || limit - raw.offset < LocalSize)
    return damaged(error, where + ": overlapping entries");

  if (!source->read(raw.offset, header, sizeof(header), error))
    return false;

  const size_t nameSize = util::readLE16(header + 26);
  const size_t extraSize = util::readLE16(header + 28);

  if (util::readLE32(header) != LocalSignature ||
      limit - raw.offset - LocalSize < nameSize + extraSize)
    return damaged(error, where + ": bad local header");

  std::vector<uint8_t> rest(nameSize + extraSize);

  if (!rest.empty() &&
      !source->read(raw.offset + LocalSize, rest.data(), rest.size(), error))
    return false;

  const uint16_t flags = util::readLE16(header + 6);
  const uint16_t structural =
      FlagEncrypted | FlagDescriptor | FlagStrongEncryption;

  if (nameSize != raw.name.size() ||
      !std::equal(raw.name.begin(), raw.name.end(), rest.begin(),
                  [](char a, uint8_t b) {
                    return static_cast<uint8_t>(a) == b;
                  }) ||
      util::readLE16(header + 8) != raw.method ||
      (flags & structural) != (raw.flags & structural))
    return damaged(error, where + ": the local header differs from the "
                                  "central directory");

  uint64_t compressedSize = util::readLE32(header + 18);
  uint64_t size = util::readLE32(header + 22);
  uint64_t *const fields[] = {&size, &compressedSize};

  if (!readZip64(rest.data() + nameSize, extraSize, fields, 2))
    return damaged(error, where + ": Zip64 fields are missing");

  const uint32_t crc = util::readLE32(header + 14);
  const bool descriptor = (flags & FlagDescriptor) != 0;

  // With a data descriptor the fields of the local header are zero or those
  // of the directory.
  if ((crc != raw.crc && !(descriptor && crc == 0)) ||
      (compressedSize != raw.compressedSize &&
       !(descriptor && compressedSize == 0)) ||
      (size != raw.size && !(descriptor && size == 0)))
    return damaged(error, where + ": the local header differs from the "
                                  "central directory");

  entry.dataOffset = raw.offset + LocalSize + nameSize + extraSize;

  if (raw.compressedSize > limit - entry.dataOffset)
    return damaged(error, where + ": the data is outside of the archive");

  entryEnd = entry.dataOffset + raw.compressedSize;

  if (!descriptor)
    return true;

  // The descriptor has 32 or 64 bit sizes, with or without a signature.
  uint8_t bytes[24] = {0};
  const size_t available =
      static_cast<size_t>(std::min<uint64_t>(sizeof(bytes), limit - entryEnd));

  if (available != 0 && !source->read(entryEnd, bytes, available, error))
    return false;

  size_t length = 0;

  for (const size_t width : {size_t(4), size_t(8)}) {
    for (const size_t start : {size_t(4), size_t(0)}) {
      const size_t need = start + 4 + 2 * width;

      if (need > available ||
          (start == 4 && util::readLE32(bytes) != DescriptorSignature) ||
          util::readLE32(bytes + start) != raw.crc)
        continue;

      const uint8_t *sizes = bytes + start + 4;
      const uint64_t first = width == 4 ? util::readLE32(sizes)
                                        : util::readLE64(sizes);
      const uint64_t second = width == 4 ? util::readLE32(sizes + 4)
                                         : util::readLE64(sizes + 8);

      // The one that ends where the next part starts wins.
      if (first == raw.compressedSize && second == raw.size &&
          (length == 0 || entryEnd + need == limit))
        length = need;
    }
  }

  if (length == 0)
    return damaged(error, where + ": bad data descriptor");

  entryEnd += length;
  return true;
}

bool ZipReader::open(const Source &input, const ZipLimits &limits,
                     std::string &error) {
  source = &input;
  list.clear();
  uncovered.clear();
  uint64_t offset = 0, size = 0, count = 0, end = 0;

  if (!findDirectory(offset, size, count, end, error))
    return false;

  if (size > limits.maxDirectoryBytes) {
    error = "the central directory of the ZIP archive is larger than " +
            std::to_string(limits.maxDirectoryBytes) + " bytes";
    return false;
  }

  std::vector<uint8_t> directory(static_cast<size_t>(size));

  if (!directory.empty() &&
      !source->read(offset, directory.data(), directory.size(), error))
    return false;

  std::vector<Raw> raws;

  if (!parseDirectory(directory, count, limits, raws, error)) {
    list.clear();
    return false;
  }

  // The entries in the order of their data.
  std::vector<size_t> order(raws.size());

  for (size_t i = 0; i < order.size(); i++)
    order[i] = i;

  std::sort(order.begin(), order.end(), [&raws](size_t a, size_t b) {
    return raws[a].offset < raws[b].offset;
  });

  uint64_t covered = 0;

  for (size_t i = 0; i < order.size(); i++) {
    const Raw &raw = raws[order[i]];
    const uint64_t limit =
        i + 1 < order.size() ? raws[order[i + 1]].offset : offset;
    uint64_t entryEnd = 0;

    if (raw.offset < covered ||
        !readLocal(raw, std::min(limit, offset), list[order[i]], entryEnd,
                   error)) {
      if (error.empty() || raw.offset < covered)
        damaged(error, raw.name + ": overlapping entries");

      list.clear();
      return false;
    }

    if (raw.offset != covered)
      uncovered.push_back(
          std::to_string(raw.offset - covered) + " bytes before " +
          (covered == 0 ? "the first entry" : "an entry"));

    covered = entryEnd;
  }

  if (covered != offset)
    uncovered.push_back(std::to_string(offset - covered) +
                        " bytes before the central directory");

  return true;
}

bool ZipReader::read(const ZipEntry &entry, compress::Sink &output,
                     std::string &error) const {
  if (!entry.unsupported.empty()) {
    error = entry.unsupported;
    return false;
  }

  // Counts and checks what goes to 'output'.
  struct Checking : compress::Sink {
    Checking(compress::Sink &output, uint64_t size)
        : output(output), size(size), written(0), crc(0), tooLong(false),
          failed(false) {}

    bool write(const uint8_t *data, size_t count) override {
      if (count > size - written) {
        tooLong = true;
        return false;
      }

      crc = compress::crc32(crc, data, count);
      written += count;
      failed = !output.write(data, count);
      return !failed;
    }

    compress::Sink &output;
    uint64_t size;
    uint64_t written;
    uint32_t crc;
    bool tooLong;
    bool failed;
  } checking(output, entry.size);

  // The compressed bytes of the entry.
  struct Range : compress::StreamInput {
    Range(const Source &source, uint64_t offset, uint64_t left)
        : source(source), offset(offset), left(left) {}

    bool read(uint8_t *buffer, size_t capacity, size_t &count,
              std::string &error) override {
      count = static_cast<size_t>(std::min<uint64_t>(capacity, left));

      if (count != 0 && !source.read(offset, buffer, count, error))
        return false;

      offset += count;
      left -= count;
      return true;
    }

    const Source &source;
    uint64_t offset;
    uint64_t left;
  } range(*source, entry.dataOffset, entry.compressedSize);

  bool good = true;

  if (entry.method == MethodStored) {
    if (entry.compressedSize != entry.size) {
      error = entry.name + ": wrong size";
      return false;
    }

    std::vector<uint8_t> block(BlockSize);

    for (size_t count = 1; good && count != 0;) {
      good = range.read(block.data(), block.size(), count, error) &&
             (count == 0 || checking.write(block.data(), count));
    }
  } else {
    good = compress::decodeDeflateStream(range, checking, error);
  }

  if (checking.tooLong || (good && checking.written != entry.size)) {
    error = entry.name + ": wrong size";
    return false;
  }

  if (!good) {
    error = entry.name + ": " +
            (checking.failed ? "cannot write the data" : error);
    return false;
  }

  if (checking.crc != entry.crc) {
    error = entry.name + ": wrong CRC";
    return false;
  }

  return true;
}

} // namespace archive
