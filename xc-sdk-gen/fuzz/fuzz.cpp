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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

// libFuzzer targets for the parsers of xc-sdk-gen. Each target is built into
// a program of its own (see Makefile), with -DFUZZ_TARGET_<NAME>. Errors in
// the input are fine; crashes, hangs and sanitizer reports are not.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "archive/cpio.h"
#include "archive/pbzx.h"
#include "archive/source.h"
#include "archive/xar.h"
#include "compress/adc.h"
#include "compress/bzip2.h"
#include "compress/inflate.h"
#include "compress/xz.h"
#include "image/hfsplus.h"
#include "image/partitions.h"
#include "image/udif.h"

namespace {

// Each target uses only some of the helpers.
#define FUZZ_UNUSED __attribute__((unused))

// The first byte of the input chooses the format and the sizes of the pieces
// in which the rest is decoded, so that the resumable parts are reached.
FUZZ_UNUSED void fuzzInflate(const uint8_t *data, size_t size) {
  if (size < 2)
    return;

  compress::Inflater inflater(data[0] & 1 ? compress::Inflater::ZLIB
                                          : compress::Inflater::RAW);
  size_t inChunk = 1 + (data[0] >> 1 & 15) * (data[0] >> 5 & 7 ? 37 : 1);
  size_t outChunk = 1 + (data[1] & 15) * (data[1] >> 4 ? 211 : 1);
  data += 2;
  size -= 2;
  std::vector<uint8_t> held;
  std::vector<uint8_t> out(outChunk);
  size_t pos = 0;
  bool wantInput = true;
  uint64_t total = 0;

  for (;;) {
    if (wantInput) {
      size_t take = std::min(inChunk, size - pos);
      held.insert(held.end(), data + pos, data + pos + take);
      pos += take;
    }

    size_t inSize = held.size();
    size_t outSize = outChunk;
    compress::Inflater::Status status =
        inflater.inflate(held.data(), inSize, out.data(), outSize);
    held.erase(held.begin(), held.begin() + inSize);
    total += outSize;

    if (status == compress::Inflater::DONE ||
        status == compress::Inflater::FAILED)
      return;

    wantInput = status == compress::Inflater::NEED_INPUT;

    // Stop at the end of the input, and before a stream that expands without
    // end (a match of 258 bytes takes a few bits).
    if ((wantInput && pos == size) || total > (64u << 20))
      return;
  }
}

FUZZ_UNUSED void fuzzXz(const uint8_t *data, size_t size) {
  std::vector<uint8_t> out;
  std::string error;
  compress::decodeXz(data, size, out, 8u << 20, error, 64u << 20);
}

FUZZ_UNUSED void fuzzBzip2(const uint8_t *data, size_t size) {
  std::vector<uint8_t> out;
  std::string error;
  compress::decodeBzip2(data, size, out, 8u << 20, error);
}

FUZZ_UNUSED void fuzzAdc(const uint8_t *data, size_t size) {
  std::vector<uint8_t> out(1u << 20);
  size_t outSize = 0;
  std::string error;
  compress::decodeAdc(data, size, out.data(), out.size(), outSize, error);

  if (outSize > out.size())
    __builtin_trap();
}

FUZZ_UNUSED void fuzzUdif(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  image::UdifImage udif(1u << 20);
  std::string error;

  if (!udif.open(source, error))
    return;

  // Reads at the start, the end and in the middle of the disk, and the
  // partition table.
  const uint64_t disk = udif.size();
  std::vector<uint8_t> buffer(70000);

  for (uint64_t offset : {uint64_t(0), disk / 3, disk > buffer.size()
                                                    ? disk - buffer.size()
                                                    : uint64_t(0)}) {
    size_t count = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), disk - offset));
    udif.read(offset, buffer.data(), count, error);
  }

  std::vector<image::Partition> partitions;
  image::readPartitions(udif, partitions, error);
}

FUZZ_UNUSED void fuzzHfsplus(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  image::HfsVolume volume;
  std::string error;

  if (!volume.open(source, error))
    return;

  // Lists the entries and reads the start of each file.
  struct Reader : public image::HfsVisitor {
    explicit Reader(const image::HfsVolume &volume) : volume(volume) {}

    Action entry(const image::HfsEntry &e) override {
      uint8_t buffer[4096];
      std::string error;
      std::string target;

      if (++count > 20000)
        return STOP;

      if (e.type == image::HfsEntry::FILE && e.size > 0)
        volume.readFile(e, 0, buffer,
                        static_cast<size_t>(std::min<uint64_t>(
                            sizeof(buffer), e.size)), error);
      else if (e.type == image::HfsEntry::SYMLINK)
        volume.readLink(e, target, error);

      return CONTINUE;
    }

    const image::HfsVolume &volume;
    int count = 0;
  } reader(volume);

  volume.walk(reader, error);
}

FUZZ_UNUSED void fuzzXar(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  archive::XarReader reader;
  std::string error;

  if (!reader.open(source, error))
    return;

  for (const archive::XarFile &file : reader.files()) {
    uint64_t offset, length;

    if (reader.find(file.path) == nullptr)
      __builtin_trap();

    if (file.hasData && reader.dataRange(file, offset, length, error)) {
      if (offset + length > size)
        __builtin_trap();

      archive::SliceSource window(source, offset, length);
      uint8_t byte;
      window.read(0, &byte, length != 0 ? 1 : 0, error);
    }
  }
}

FUZZ_UNUSED void fuzzPbzx(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  std::vector<archive::PbzxChunk> chunks;
  std::string error;

  if (!archive::listPbzxChunks(source, chunks, error))
    return;

  uint64_t start = 0;

  for (const archive::PbzxChunk &chunk : chunks) {
    if (chunk.start != start || chunk.offset + chunk.storedSize > size)
      __builtin_trap();

    start += chunk.size;

    // Chunks of up to 4 MiB are decoded, so that the fuzzer does not ask for
    // gigabytes.
    if (chunk.size > (4u << 20))
      continue;

    std::vector<uint8_t> out(static_cast<size_t>(chunk.size));
    archive::decodePbzxChunk(chunk, data + chunk.offset, out.data(), error);
  }
}

// Reads and skips entries by turns; checks that the data adds up.
class FuzzCpioHandler : public archive::CpioHandler {
public:
  FuzzCpioHandler() : count(0), received(0), reading(false) {}

  Action entry(const archive::CpioEntry &entry) override {
    if (entry.dataOffset < entry.headerOffset + 77 && entry.name != "")
      __builtin_trap();

    reading = (count++ & 1) == 0;
    received = 0;
    return reading ? READ_DATA : SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *, size_t size) override {
    if (!reading || size == 0)
      __builtin_trap();

    received += size;
    return true;
  }

  bool entryEnd(const archive::CpioEntry &entry) override {
    if (received != (reading ? entry.size : 0))
      __builtin_trap();

    return true;
  }

  size_t count;
  uint64_t received;
  bool reading;
};

FUZZ_UNUSED void fuzzCpio(const uint8_t *data, size_t size) {
  if (size < 1)
    return;

  // The first byte chooses the size of the pieces, and the start offset.
  size_t piece = 1 + (data[0] & 0x7f) * ((data[0] >> 7) ? 29 : 1);
  uint64_t start = (data[0] & 1) ? 0 : 8;
  data++;
  size--;
  FuzzCpioHandler handler;
  archive::CpioReader reader(handler);
  reader.start(start);
  std::string error;

  for (size_t pos = 0; pos < size;) {
    size_t step = std::min(piece, size - pos);

    if (!reader.feed(data + pos, step, error))
      return;

    pos += step;

    if (reader.offset() != start + pos)
      __builtin_trap();
  }
}

} // unnamed namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
#if defined(FUZZ_TARGET_INFLATE)
  fuzzInflate(data, size);
#elif defined(FUZZ_TARGET_XZ)
  fuzzXz(data, size);
#elif defined(FUZZ_TARGET_BZIP2)
  fuzzBzip2(data, size);
#elif defined(FUZZ_TARGET_HFSPLUS)
  fuzzHfsplus(data, size);
#elif defined(FUZZ_TARGET_UDIF)
  fuzzUdif(data, size);
#elif defined(FUZZ_TARGET_ADC)
  fuzzAdc(data, size);
#elif defined(FUZZ_TARGET_XAR)
  fuzzXar(data, size);
#elif defined(FUZZ_TARGET_PBZX)
  fuzzPbzx(data, size);
#elif defined(FUZZ_TARGET_CPIO)
  fuzzCpio(data, size);
#else
#error "no fuzz target selected"
#endif
  return 0;
}
