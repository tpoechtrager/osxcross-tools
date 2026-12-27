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

#include "common/formats/archive/pkg.h"

#include <algorithm>
#include <cstring>

#include "common/formats/archive/cpio.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/stream-cpio.h"

namespace archive {

namespace {

class NameHandler : public CpioHandler {
public:
  explicit NameHandler(const std::function<bool(const std::string &)> &visit)
      : visit(visit) {}

  Action entry(const CpioEntry &entry) override {
    return visit(entry.name) ? SKIP_DATA : STOP;
  }

private:
  const std::function<bool(const std::string &)> &visit;
};

bool hasPrefix(const uint8_t *data, size_t size, const char *magic,
               size_t length) {
  return size >= length && memcmp(data, magic, length) == 0;
}

// Feeds the decoded pbzx stream to the reader, chunk by chunk.
bool readPbzx(const Source &source, CpioHandler &handler,
              std::string &error) {
  std::vector<PbzxChunk> chunks;

  if (!listPbzxChunks(source, chunks, error))
    return false;

  CpioReader reader(handler);
  reader.start(0);
  std::vector<uint8_t> stored, decoded;

  for (const PbzxChunk &chunk : chunks) {
    if (reader.stopped() || reader.finished())
      return true;

    stored.resize(static_cast<size_t>(chunk.storedSize));
    decoded.resize(static_cast<size_t>(chunk.size));

    if (!source.read(chunk.offset, stored.data(), stored.size(), error))
      return false;

    if (chunk.raw)
      decoded = stored;
    else if (!decodePbzxChunk(chunk, stored.data(), decoded.data(), error))
      return false;

    if (!reader.feed(decoded.data(), decoded.size(), error))
      return false;
  }

  if (!reader.stopped() && !reader.finished()) {
    error = "the cpio archive ends without its trailer";
    return false;
  }

  return true;
}

} // unnamed namespace

std::vector<const XarFile *> findPayloads(const XarReader &reader) {
  std::vector<const XarFile *> found;

  for (const XarFile &file : reader.files()) {
    if (isComponentMember(file, "Payload") ||
        isComponentMember(file, "LargeSegmentedPayload"))
      found.push_back(&file);
  }

  return found;
}

bool isComponentMember(const XarFile &file, const std::string &member) {
  if (file.type != "file" || !file.hasData)
    return false;

  const size_t slash = file.path.rfind('/');
  const std::string name =
      slash == std::string::npos ? file.path : file.path.substr(slash + 1);
  const std::string parent =
      slash == std::string::npos ? std::string() : file.path.substr(0, slash);

  if (name != member)
    return false;

  for (size_t start = 0; !parent.empty();) {
    const size_t end = parent.find('/', start);
    const size_t length =
        (end == std::string::npos ? parent.size() : end) - start;

    if (length <= 4 || parent.compare(start + length - 4, 4, ".pkg") != 0)
      return false;

    if (end == std::string::npos)
      break;

    start = end + 1;
  }

  return true;
}

std::vector<const XarFile *> findComponentMembers(const XarReader &reader,
                                                  const std::string &member) {
  std::vector<const XarFile *> found;

  for (const XarFile &file : reader.files()) {
    if (isComponentMember(file, member))
      found.push_back(&file);
  }

  return found;
}

PayloadKind probePayload(const Source &source) {
  uint8_t head[8];
  const size_t size =
      static_cast<size_t>(std::min<uint64_t>(sizeof(head), source.size()));
  std::string error;

  if (size == 0 || !source.read(0, head, size, error))
    return PAYLOAD_UNKNOWN;

  if (hasPrefix(head, size, "070707", 6) ||
      hasPrefix(head, size, "070701", 6) ||
      hasPrefix(head, size, "070702", 6))
    return PAYLOAD_CPIO;

  if (hasPrefix(head, size, "\x1f\x8b", 2))
    return PAYLOAD_GZIP;

  if (hasPrefix(head, size, "\xfd" "7zXZ\x00", 6))
    return PAYLOAD_XZ;

  if (hasPrefix(head, size, "BZh", 3))
    return PAYLOAD_BZIP2;

  for (const char *magic : {"pbzx", "pbzz", "pbze", "pbz4", "pbzb"}) {
    if (hasPrefix(head, size, magic, 4))
      return PAYLOAD_PBZX;
  }

  return PAYLOAD_UNKNOWN;
}

bool listPayload(const XarReader &reader, const XarFile &payload,
                 const std::function<bool(const std::string &)> &visit,
                 std::string &error) {
  NameHandler handler(visit);
  return readPayload(reader, payload, handler, error);
}

bool readPayload(const XarReader &reader, const XarFile &payload,
                 CpioHandler &handler, std::string &error) {
  if (payload.encoding != XarFile::STORED) {
    error = "'" + payload.path + "' is compressed by the archive";
    return false;
  }

  uint64_t offset = 0, length = 0;

  if (!reader.dataRange(payload, offset, length, error))
    return false;

  const SliceSource slice(reader.getSource(), offset, length);

  switch (probePayload(slice)) {
  case PAYLOAD_GZIP:
    return readCpioStream(CPIO_GZIP, slice, handler, error);
  case PAYLOAD_XZ:
    return readCpioStream(CPIO_XZ, slice, handler, error);
  case PAYLOAD_BZIP2:
    return readCpioStream(CPIO_BZIP2, slice, handler, error);
  case PAYLOAD_PBZX:
    return readPbzx(slice, handler, error);
  case PAYLOAD_CPIO:
    break;
  case PAYLOAD_UNKNOWN:
    error = "'" + payload.path + "' is not a cpio archive";
    return false;
  }

  CpioReader cpio(handler);
  cpio.start(0);
  std::vector<uint8_t> buffer(1u << 20);

  for (uint64_t position = 0;
       position < slice.size() && !cpio.stopped() && !cpio.finished();) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), slice.size() - position));

    if (!slice.read(position, buffer.data(), part, error) ||
        !cpio.feed(buffer.data(), part, error))
      return false;

    position += part;
  }

  if (!cpio.stopped() && !cpio.finished()) {
    error = "'" + payload.path + "': the cpio archive ends without its "
            "trailer";
    return false;
  }

  return true;
}

} // namespace archive
