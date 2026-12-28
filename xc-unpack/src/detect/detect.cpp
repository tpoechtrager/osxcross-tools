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

#include "detect/detect.h"

#include <algorithm>
#include <cstring>

#include "common/base/udif/trailer.h"
#include "common/formats/image/sparse.h"
#include "common/formats/archive/macbinary.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/bzip2.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/xz.h"
#include "common/formats/image/apfs/container.h"

namespace detect {

namespace {

struct Name {
  Format format;
  const char *name;
  const char *title;
};

const Name Names[] = {
    {XAR, "xar", "XAR archive"},
    {XIP, "xip", "Xcode .xip"},
    {PBZX, "pbzx", "pbzx stream"},
    {AEA, "aea", "Apple Encrypted Archive"},
    {AAR, "aar", "Apple Archive stream"},
    {CPIO, "cpio", "cpio archive"},
    {GZIP, "gzip", "gzip stream"},
    {GZIP_CPIO, "gzip-cpio", "gzip-compressed cpio archive"},
    {MACBINARY, "macbinary", "MacBinary file"},
    {UDIF, "udif", "UDIF disk image"},
    {SPARSE, "sparse", "sparse disk image"},
    {DISK, "disk", "raw disk image"},
    {XZ, "xz", "xz stream"},
    {BZIP2, "bzip2", "bzip2 stream"},
    {XZ_CPIO, "xz-cpio", "xz-compressed cpio archive"},
    {BZIP2_CPIO, "bzip2-cpio", "bzip2-compressed cpio archive"},
    {PKG, "pkg", "installer package"},
    {APFS, "apfs", "APFS container"}};

class SourceInput : public compress::StreamInput {
public:
  explicit SourceInput(const archive::Source &source)
      : source(source), position(0) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &error) override {
    count = static_cast<size_t>(
        std::min<uint64_t>(capacity, source.size() - position));

    if (!source.read(position, buffer, count, error))
      return false;

    position += count;
    return true;
  }

private:
  const archive::Source &source;
  uint64_t position;
};

// Keeps the first bytes and refuses the rest, which ends the decoder.
class HeadSink : public compress::Sink {
public:
  HeadSink(uint8_t *head, size_t size) : head(head), size(size), count(0) {}

  bool write(const uint8_t *data, size_t length) override {
    const size_t take = std::min(length, size - count);
    memcpy(head + count, data, take);
    count += take;
    return count < size;
  }

  uint8_t *head;
  size_t size;
  size_t count;
};

// XIP for a XAR archive with a stored member Content that is a pbzx stream,
// PKG for an installer package, else XAR.
Format classifyXar(const archive::Source &source) {
  archive::XarReader reader;
  std::string error;

  if (!reader.open(source, error))
    return XAR;

  const archive::XarFile *content = reader.find("Content");
  uint64_t offset = 0, length = 0;
  uint8_t magic[4];

  if (content != nullptr && content->hasData &&
      content->encoding == archive::XarFile::STORED &&
      reader.dataRange(*content, offset, length, error) && length >= 4 &&
      source.read(offset, magic, sizeof(magic), error) &&
      memcmp(magic, "pbzx", 4) == 0)
    return XIP;

  std::vector<std::string> paths;

  for (const archive::XarFile &file : reader.files()) {
    if (file.type == "file")
      paths.push_back(file.path);
  }

  return isPackage(paths) ? PKG : XAR;
}

// Whether the source starts like a disk, see detect.h.
bool isRawDisk(const archive::Source &source) {
  uint8_t head[4096 + 8] = {};
  std::string error;
  const size_t size = static_cast<size_t>(
      std::min<uint64_t>(sizeof(head), source.size()));

  if (size < 1536 || !source.read(0, head, size, error))
    return false;

  // GPT with sectors of 512 or 4096 bytes, and an Apple partition map.
  if (memcmp(head + 512, "EFI PART", 8) == 0 ||
      memcmp(head + 4096, "EFI PART", 8) == 0 ||
      memcmp(head + 512, "PM\0\0", 4) == 0)
    return true;

  if (head[510] == 0x55 && head[511] == 0xaa) {
    for (size_t entry = 446; entry < 510; entry += 16) {
      if (head[entry + 4] == 0xaf)
        return true;
    }
  }

  // HFS+ and HFSX with their versions, and an HFS volume that wraps one.
  const uint8_t *volume = head + 1024;
  return memcmp(volume, "H+\0\4", 4) == 0 ||
         memcmp(volume, "HX\0\5", 4) == 0 ||
         (memcmp(volume, "BD", 2) == 0 && memcmp(volume + 0x7c, "H+", 2) == 0);
}

} // unnamed namespace

bool isCpioMagic(const uint8_t *bytes) {
  return memcmp(bytes, "070707", 6) == 0 || memcmp(bytes, "070701", 6) == 0 ||
         memcmp(bytes, "070702", 6) == 0;
}

bool isPackage(const std::vector<std::string> &paths) {
  for (const std::string &path : paths) {
    if (path == "Distribution")
      return true;

    for (const std::string name : {"Payload", "LargeSegmentedPayload"}) {
      const std::string suffix = ".pkg/" + name;

      if (path == name ||
          (path.size() > suffix.size() &&
           path.compare(path.size() - suffix.size(), suffix.size(), suffix) ==
               0 &&
           path.find('/') == path.size() - suffix.size() + 4))
        return true;
    }
  }

  return false;
}

const char *formatName(Format format) {
  for (const Name &entry : Names) {
    if (entry.format == format)
      return entry.name;
  }

  return "unknown";
}

const char *formatTitle(Format format) {
  for (const Name &entry : Names) {
    if (entry.format == format)
      return entry.title;
  }

  return "unknown format";
}

bool parseFormatName(const std::string &name, Format &format) {
  for (const Name &entry : Names) {
    if (name == entry.name) {
      format = entry.format;
      return true;
    }
  }

  return false;
}

std::string formatNames() {
  std::string names;

  for (const Name &entry : Names)
    names += std::string(names.empty() ? "" : ", ") + entry.name;

  return names;
}

bool decodedHead(const archive::Source &source, Compression compression,
                 uint8_t *head, size_t size, size_t &count,
                 std::string *reason) {
  SourceInput input(source);
  HeadSink sink(head, size);
  std::string error;
  bool ok;

  switch (compression) {
  case COMPRESSION_XZ:
    ok = compress::decodeXzStream(input, sink, error);
    break;
  case COMPRESSION_BZIP2:
    ok = compress::decodeBzip2Stream(input, sink, error);
    break;
  default:
    ok = compress::decodeGzipStream(input, sink, error);
    break;
  }

  count = sink.count;
  // The sink ends the decoder when it has enough, which is an error of the
  // output for the decoder.
  if (!ok && sink.count != size && reason != nullptr)
    *reason = error;

  return ok || sink.count == size;
}

namespace {

// Whether the decoded start of a compressed file is a cpio magic.
bool holdsCpio(const archive::Source &source, Compression compression) {
  uint8_t decoded[6];
  size_t count = 0;

  return decodedHead(source, compression, decoded, sizeof(decoded), count) &&
         count == sizeof(decoded) && isCpioMagic(decoded);
}

} // unnamed namespace

Format detectFormat(const archive::Source &source) {
  archive::MacBinaryHeader macbinary;

  if (archive::readMacBinaryHeader(source, macbinary))
    return MACBINARY;

  // Before the trailer: a sparse image can store one at its end.
  if (image::SparseImage::detect(source))
    return SPARSE;

  std::string error;

  if (source.size() >= udif::TrailerSize) {
    uint8_t trailer[4];

    if (source.read(source.size() - udif::TrailerSize, trailer,
                    sizeof(trailer), error) &&
        udif::hasMagic(trailer))
      return UDIF;
  }

  if (image::apfs::Container::detect(source))
    return APFS;

  uint8_t head[6];
  const size_t size = static_cast<size_t>(
      std::min<uint64_t>(sizeof(head), source.size()));

  if (size == 0 || !source.read(0, head, size, error))
    return UNKNOWN_FORMAT;

  if (size >= 4 && memcmp(head, "xar!", 4) == 0)
    return classifyXar(source);

  if (size >= 4 && memcmp(head, "pbz", 3) == 0 &&
      head[3] != 0 && strchr("xezb4", head[3]) != nullptr)
    return PBZX;

  if (size >= 4 && memcmp(head, "AEA1", 4) == 0)
    return AEA;

  if (size >= 4 && memcmp(head, "AA01", 4) == 0)
    return AAR;

  if (size == 6 && isCpioMagic(head))
    return CPIO;

  if (size >= 6 && memcmp(head, "\xfd" "7zXZ", 5) == 0)
    return holdsCpio(source, COMPRESSION_XZ) ? XZ_CPIO : XZ;

  if (size >= 3 && memcmp(head, "BZh", 3) == 0)
    return holdsCpio(source, COMPRESSION_BZIP2) ? BZIP2_CPIO : BZIP2;

  if (size >= 2 && head[0] == 0x1f && head[1] == 0x8b)
    return holdsCpio(source, COMPRESSION_GZIP) ? GZIP_CPIO : GZIP;

  uint8_t magic[4];

  if (source.size() >= 36 &&
      source.read(32, magic, sizeof(magic), error) &&
      memcmp(magic, "NXSB", sizeof(magic)) == 0)
    return APFS;

  return isRawDisk(source) ? DISK : UNKNOWN_FORMAT;
}

} // namespace detect
