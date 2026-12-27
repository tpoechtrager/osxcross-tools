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

#include "common/formats/archive/pbzx.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/bytes.h"
#include "common/base/util/ordered-pool.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/compress/xz.h"
#include "common/formats/compress/zlib.h"

namespace archive {

namespace {

const int PbzxXzLevel = 6; // a dictionary of 8 MiB

// One chunk: compresses its data into the bytes of the stream.
class PbzxJob : public util::OrderedJob {
public:
  explicit PbzxJob(std::vector<uint8_t> data) : data(std::move(data)) {}

  void run() override {
    compress::XzBlock block;
    compress::XzStream stream;
    std::vector<uint8_t> packed, trailer;

    if (!compress::encodeXzBlock(PbzxXzLevel, data.data(), data.size(), block,
                                 error))
      return;

    stream.header(packed);
    packed.insert(packed.end(), block.data.begin(), block.data.end());

    if (!stream.add(block, error) || !stream.trailer(trailer, error))
      return;

    packed.insert(packed.end(), trailer.begin(), trailer.end());
    const std::vector<uint8_t> &stored =
        packed.size() < data.size() ? packed : data;
    util::appendBE64(chunk, data.size());
    util::appendBE64(chunk, stored.size());
    chunk.insert(chunk.end(), stored.begin(), stored.end());
    std::vector<uint8_t>().swap(data);
  }

  std::vector<uint8_t> data;
  std::vector<uint8_t> chunk; // the result, empty after an error
  std::string error;
};

} // unnamed namespace

struct PbzxWriter::Impl {
  Impl(compress::Sink &output, unsigned threads)
      : output(output), capacity(std::max(threads, 1u) + 1), pending(0),
        started(false), pool(std::max(threads, 1u), capacity) {}

  bool fail(const std::string &reason) {
    if (error.empty())
      error = reason;

    pool.abort();
    return false;
  }

  bool start() {
    if (started)
      return true;

    started = true;
    std::vector<uint8_t> header = {'p', 'b', 'z', 'x'};
    util::appendBE64(header, PbzxChunkSize);
    return output.write(header.data(), header.size()) ||
           fail("cannot write the pbzx stream");
  }

  // Writes the oldest chunk.
  bool takeOne() {
    const std::unique_ptr<util::OrderedJob> job = pool.take();

    if (!job)
      return fail("cannot compress the pbzx stream");

    --pending;
    const PbzxJob &done = static_cast<const PbzxJob &>(*job);

    if (done.chunk.empty())
      return fail(done.error);

    return output.write(done.chunk.data(), done.chunk.size()) ||
           fail("cannot write the pbzx stream");
  }

  bool submit() {
    if (!start() || (pending == capacity && !takeOne()))
      return false;

    std::unique_ptr<util::OrderedJob> job(new PbzxJob(std::move(input)));
    input = std::vector<uint8_t>();

    if (!pool.submit(std::move(job)))
      return fail("cannot start a thread to compress");

    ++pending;
    return true;
  }

  compress::Sink &output;
  const size_t capacity;
  size_t pending;
  bool started;
  std::vector<uint8_t> input; // of the next chunk
  std::string error;
  util::OrderedPool pool;
};

PbzxWriter::PbzxWriter(compress::Sink &output, unsigned threads)
    : impl(new Impl(output, threads)) {}

PbzxWriter::~PbzxWriter() { impl->pool.abort(); }

bool PbzxWriter::write(const uint8_t *data, size_t size) {
  if (!impl->error.empty())
    return false;

  while (size > 0) {
    const size_t count =
        std::min(size, PbzxChunkSize - impl->input.size());
    impl->input.insert(impl->input.end(), data, data + count);
    data += count;
    size -= count;

    if (impl->input.size() == PbzxChunkSize && !impl->submit())
      return false;
  }

  return true;
}

bool PbzxWriter::finish(std::string &error) {
  bool done = impl->error.empty() &&
              (impl->input.empty() ? impl->start() : impl->submit());

  while (done && impl->pending > 0)
    done = impl->takeOne();

  if (!done)
    error = impl->error;

  return done;
}

bool listPbzxChunks(const Source &source, std::vector<PbzxChunk> &chunks,
                    std::string &error) {
  const uint64_t total = source.size();
  uint8_t header[16];
  chunks.clear();

  if (total < 12) {
    error = "too short for a pbzx stream";
    return false;
  }

  if (!source.read(0, header, 12, error))
    return false;

  const char kind = header[3];

  if (memcmp(header, "pbz", 3) != 0 ||
      (kind != 'x' && kind != 'e' && kind != 'z' && kind != '4' &&
       kind != 'b')) {
    error = "not a pbzx stream";
    return false;
  }

  uint64_t position = 12;
  uint64_t start = 0;

  while (position < total) {
    if (total - position < 16) {
      error = "a pbzx chunk header is cut off";
      chunks.clear();
      return false;
    }

    if (!source.read(position, header, 16, error)) {
      chunks.clear();
      return false;
    }

    PbzxChunk chunk;
    chunk.size = util::readBE64(header);
    chunk.storedSize = util::readBE64(header + 8);
    chunk.offset = position + 16;
    chunk.start = start;
    chunk.raw = chunk.size == chunk.storedSize;
    chunk.kind = static_cast<char>(kind);

    if (chunk.size == 0 || chunk.storedSize == 0 ||
        chunk.size > PbzxMaxChunkSize ||
        chunk.storedSize > pbzxMaxStoredSize(chunk.size)) {
      error = "invalid size of a pbzx chunk";
      chunks.clear();
      return false;
    }

    if (chunk.storedSize > total - chunk.offset) {
      error = "a pbzx chunk is cut off";
      chunks.clear();
      return false;
    }

    chunks.push_back(chunk);
    position = chunk.offset + chunk.storedSize;
    start += chunk.size;
  }

  return true;
}

bool decodePbzxChunk(const PbzxChunk &chunk, const uint8_t *stored,
                     uint8_t *out, std::string &error) {
  if (chunk.raw) {
    memcpy(out, stored, static_cast<size_t>(chunk.size));
    return true;
  }

  size_t written = 0;

  if (chunk.kind == 'z') {
    if (compress::decodeZlib(stored, static_cast<size_t>(chunk.storedSize),
                             out, static_cast<size_t>(chunk.size), written,
                             error) != compress::ZLIB_OK)
      return false;
  } else if (chunk.kind == 'e') {
    // One byte of room tells data that is too long from data that fits.
    std::vector<uint8_t> room(static_cast<size_t>(chunk.size) + 1);

    if (!compress::decodeLzfse(stored, static_cast<size_t>(chunk.storedSize),
                               room.data(), room.size(), written, error))
      return false;

    if (written == chunk.size)
      memcpy(out, room.data(), written);
  } else if (chunk.kind != 'x') {
    error = std::string("the compression of this stream (pbz") + chunk.kind +
            ", " + (chunk.kind == '4' ? "LZ4" : "LZBITMAP") +
            ") is not supported";
    return false;
  } else if (!compress::decodeXz(stored,
                                 static_cast<size_t>(chunk.storedSize), out,
                                 static_cast<size_t>(chunk.size), written,
                                 error)) {
    return false;
  }

  if (written != chunk.size) {
    error = "a pbzx chunk decodes to fewer bytes than its header says";
    return false;
  }

  return true;
}

} // namespace archive
