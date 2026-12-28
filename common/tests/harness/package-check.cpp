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

#include "common/tests/harness/package-check.h"

#include <algorithm>

#include "common/base/util/bytes.h"
#include "common/base/util/cksum.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/sink.h"

namespace harness {

namespace {

class Input : public compress::StreamInput {
public:
  explicit Input(const std::vector<uint8_t> &bytes) : bytes(bytes), at(0) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &) override {
    count = std::min(capacity, bytes.size() - at);
    std::copy(bytes.begin() + at, bytes.begin() + at + count, buffer);
    at += count;
    return true;
  }

private:
  const std::vector<uint8_t> &bytes;
  size_t at;
};

struct Collector : archive::CpioHandler {
  Action entry(const archive::CpioEntry &entry) override {
    CheckedEntry &result = entries[entry.name];
    result.mode = entry.mode;
    result.uid = entry.uid;
    result.gid = entry.gid;
    result.mtime = entry.mtime;
    name = entry.name;
    order.push_back(entry.name);
    return READ_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *data,
            size_t size) override {
    entries[name].data.append(reinterpret_cast<const char *>(data), size);
    return true;
  }

  std::map<std::string, CheckedEntry> entries;
  std::vector<std::string> order;
  std::string name;
};

std::string decodePbzx(const std::vector<uint8_t> &packed,
                       std::vector<uint8_t> &plain) {
  const archive::MemorySource source(packed.data(), packed.size());
  std::vector<archive::PbzxChunk> chunks;
  std::string error;

  if (!archive::listPbzxChunks(source, chunks, error))
    return error;

  for (const archive::PbzxChunk &chunk : chunks) {
    std::vector<uint8_t> data(static_cast<size_t>(chunk.size));

    if (!archive::decodePbzxChunk(chunk, packed.data() + chunk.offset,
                                  data.data(), error))
      return error;

    plain.insert(plain.end(), data.begin(), data.end());
  }

  return std::string();
}

std::string readCpio(const std::vector<uint8_t> &packed, Collector &collector) {
  compress::MemorySink plain;
  std::string error;

  Input input(packed);

  if (packed.size() > 4 && std::equal(packed.begin(), packed.begin() + 4,
                                      "pbzx")) {
    const std::string problem = decodePbzx(packed, plain.bytes);

    if (!problem.empty())
      return "pbzx: " + problem;
  } else if (!compress::decodeGzipStream(input, plain, error)) {
    return "gzip: " + error;
  }

  archive::CpioReader reader(collector);

  if (!reader.feed(plain.bytes.data(), plain.bytes.size(), error))
    return "cpio: " + error;

  return std::string();
}

uint32_t checksum(const std::string &data) {
  util::PosixCksum sum;
  sum.update(reinterpret_cast<const uint8_t *>(data.data()), data.size());
  return sum.finish();
}

std::string sha1(const std::vector<uint8_t> &data) {
  return util::toHex(crypto::hash(crypto::SHA1, data));
}

bool isCompanion(const std::string &path) {
  const std::string name = path.substr(path.rfind('/') + 1);
  return name.compare(0, 2, "._") == 0;
}

// The payload against the Bom.
std::string compare(const CheckedPackage &package) {
  if (package.bom.paths.size() != package.payload.size())
    return "the Bom and the payload differ in their number of entries";

  uint64_t blocks = 0, bytes = 0, files = 0;
  std::map<uint32_t, bool> counted;
  // A package of components has a root without a mode in its Bom, and names
  // the directories that lead to the components with a type and mode only.
  bool components = false;

  for (const BomPath &path : package.bom.paths) {
    const auto found = package.payload.find(path.path);

    if (found == package.payload.end())
      return path.path + " is not in the payload";

    const CheckedEntry &entry = found->second;
    const std::string name = path.path + ": ";

    if (path.path == "." && path.mode == 0)
      components = true;

    if (components && (path.flags & 0xf) == 1 && path.type == 2) {
      if (path.size != 0 || path.mtime != 0 ||
          path.mode != (path.path == "." ? 0u : 040755u))
        return name + "a folder between has a size, time or other mode";

      continue;
    }

    if (isCompanion(path.path)) {
      if (path.size != 0 || path.mtime != 0 || (path.flags & 0xf) != 1)
        return name + "a \"._\" entry has a size, time or checksum";

      continue;
    }

    if (path.mode != entry.mode || path.uid != entry.uid ||
        path.gid != entry.gid || path.mtime != entry.mtime)
      return name + "the mode, owner or time differ";

    const bool directory = path.type == 2;

    if (!directory && (path.size != entry.data.size() ||
                       path.checksum != checksum(entry.data)))
      return name + "the size or checksum differ";

    if (path.type == 3 && path.target != entry.data)
      return name + "the link targets differ";

    ++files;
    bytes += path.size;

    if (!counted[path.recordBlock])
      blocks += (path.size + 511) / 512;

    counted[path.recordBlock] = true;
  }

  if (package.info.numberOfFiles !=
      (components ? files : package.payload.size()))
    return "numberOfFiles is wrong";

  if (package.info.installKBytes != (components ? bytes / 1024 : blocks / 2))
    return "installKBytes is wrong";

  return std::string();
}

} // unnamed namespace

std::string checkPackage(const std::vector<uint8_t> &file,
                         const std::string &prefix, CheckedPackage &result) {
  result = CheckedPackage();
  const archive::MemorySource source(file.data(), file.size());
  archive::XarReader reader;
  std::string error;

  if (!reader.open(source, error))
    return error;

  std::map<std::string, std::vector<uint8_t>> members;
  std::vector<std::pair<uint64_t, std::string>> offsets;

  for (const archive::XarFile &member : reader.files()) {
    if (member.path.compare(0, prefix.size(), prefix) != 0 || !member.hasData)
      continue;

    const std::string name = member.path.substr(prefix.size());
    compress::MemorySink content;
    uint64_t offset, length;

    if (!reader.readData(member, content, error) ||
        !reader.dataRange(member, offset, length, error))
      return name + ": " + error;

    const std::vector<uint8_t> stored(file.begin() + offset,
                                      file.begin() + offset + length);

    if (sha1(stored) != member.archivedChecksum ||
        sha1(content.bytes) != member.extractedChecksum)
      return name + ": wrong checksum in the table of contents";

    members[name] = content.bytes;
    offsets.push_back(std::make_pair(member.offset, name));
  }

  std::sort(offsets.begin(), offsets.end());

  for (const auto &offset : offsets)
    result.members.push_back(offset.second);

  if (!members.count("PackageInfo"))
    return "no PackageInfo";

  if (!package::readPackageInfo(members["PackageInfo"], result.info, error))
    return error;

  if (members.count("Scripts")) {
    Collector scripts;
    const std::string problem = readCpio(members["Scripts"], scripts);

    if (!problem.empty())
      return problem;

    result.scripts = scripts.order;
  }

  const std::string payloadName =
      result.info.largeSegmented ? "LargeSegmentedPayload" : "Payload";

  if (members.count(payloadName) != result.info.hasPayload ||
      members.count("Bom") != result.info.hasPayload)
    return "Bom, Payload and <payload> do not go together";

  if (!result.info.hasPayload)
    return std::string();

  Collector payload;
  const std::string problem = readCpio(members[payloadName], payload);

  if (!problem.empty())
    return problem;

  result.payload = payload.entries;

  if (!readBom(members["Bom"], result.bom, error))
    return "Bom: " + error;

  return compare(result);
}

} // namespace harness
