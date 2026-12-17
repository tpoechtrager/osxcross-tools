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

#include "compress/xz.h"

#include <lzma.h>

#include <algorithm>
#include <cstring>

namespace compress {

namespace {

const char *describe(lzma_ret code) {
  switch (code) {
  case LZMA_MEM_ERROR:
    return "out of memory";
  case LZMA_MEMLIMIT_ERROR:
    return "stream needs more memory than allowed";
  case LZMA_FORMAT_ERROR:
    return "not an xz stream";
  case LZMA_OPTIONS_ERROR:
    return "unsupported xz options";
  case LZMA_DATA_ERROR:
    return "corrupt xz data";
  case LZMA_BUF_ERROR:
    return "truncated xz data";
  case LZMA_PROG_ERROR:
    return "invalid xz parameters";
  default:
    return "xz error";
  }
}

// One attempt to decode into a buffer of a fixed size. 'tooLarge' is set if
// the output did not fit.
bool decodeInto(const uint8_t *in, size_t inSize, uint8_t *out,
                size_t outCapacity, size_t &outSize, std::string &error,
                uint64_t memoryLimit, bool &tooLarge) {
  lzma_stream stream = LZMA_STREAM_INIT;
  tooLarge = false;
  lzma_ret code = lzma_stream_decoder(&stream, memoryLimit, LZMA_CONCATENATED);

  if (code != LZMA_OK) {
    error = describe(code);
    return false;
  }

  stream.next_in = in;
  stream.avail_in = inSize;
  stream.next_out = out;
  stream.avail_out = outCapacity;

  do {
    code = lzma_code(&stream, LZMA_FINISH);
  } while (code == LZMA_OK);

  size_t outLeft = stream.avail_out;
  outSize = outCapacity - outLeft;
  lzma_end(&stream);

  if (code == LZMA_STREAM_END)
    return true;

  // The decoder reports a buffer error when it cannot go on: either it
  // wants more input or it has nowhere to put the output.
  if (code == LZMA_BUF_ERROR && outLeft == 0) {
    tooLarge = true;
    error = "output too large";
  } else {
    error = describe(code);
  }

  return false;
}

} // unnamed namespace

bool decodeXz(const uint8_t *in, size_t inSize, uint8_t *out,
              size_t outCapacity, size_t &outSize, std::string &error,
              uint64_t memoryLimit) {
  bool tooLarge;
  return decodeInto(in, inSize, out, outCapacity, outSize, error,
                    memoryLimit, tooLarge);
}

bool decodeXz(const uint8_t *in, size_t inSize, std::vector<uint8_t> &out,
              size_t maxSize, std::string &error, uint64_t memoryLimit) {
  size_t capacity =
      std::min<size_t>(maxSize, std::max<size_t>(inSize * 8, 4096));

  for (;;) {
    size_t size = 0;
    bool tooLarge;
    out.resize(capacity);

    if (decodeInto(in, inSize, out.data(), capacity, size, error, memoryLimit,
                   tooLarge)) {
      out.resize(size);
      return true;
    }

    if (!tooLarge || capacity >= maxSize) {
      out.clear();
      return false;
    }

    capacity = capacity > maxSize / 4 ? maxSize : capacity * 4;
  }
}

uint64_t xzBlockSize(int level) {
  lzma_options_lzma lzma;

  if (level < 0 || level > 9 ||
      lzma_lzma_preset(&lzma, static_cast<uint32_t>(level)))
    return 0;

  return std::min<uint64_t>(3ull * lzma.dict_size, 64ull << 20);
}

bool encodeXzBlock(int level, const uint8_t *data, size_t size,
                   XzBlock &result, std::string &error) {
  lzma_options_lzma lzma;

  if (size == 0 || level < 0 || level > 9 ||
      lzma_lzma_preset(&lzma, static_cast<uint32_t>(level))) {
    error = "invalid xz block";
    return false;
  }

  lzma_filter filters[2];
  filters[0].id = LZMA_FILTER_LZMA2;
  filters[0].options = &lzma;
  filters[1].id = LZMA_VLI_UNKNOWN;
  filters[1].options = nullptr;

  lzma_block block;
  memset(&block, 0, sizeof(block));
  block.version = 0;
  block.check = LZMA_CHECK_CRC64;
  block.filters = filters;

  // The output is not initialized, so that only the pages that the encoder
  // writes use memory.
  const size_t capacity = lzma_block_buffer_bound(size);

  if (capacity == 0) {
    error = "xz block too large";
    return false;
  }

  std::unique_ptr<uint8_t[]> out(new uint8_t[capacity]);
  size_t position = 0;
  lzma_ret code = lzma_block_buffer_encode(&block, nullptr, data, size,
                                           out.get(), &position, capacity);

  if (code != LZMA_OK) {
    error = describe(code);
    return false;
  }

  result.data.assign(out.get(), out.get() + position);
  result.unpaddedSize = lzma_block_unpadded_size(&block);
  result.uncompressedSize = size;
  return true;
}

struct XzStream::Impl {
  Impl() : index(lzma_index_init(nullptr)) {}

  ~Impl() {
    if (index)
      lzma_index_end(index, nullptr);
  }

  lzma_index *index;
};

XzStream::XzStream() : impl(new Impl()) {}

XzStream::~XzStream() {}

void XzStream::header(std::vector<uint8_t> &out) const {
  lzma_stream_flags flags;
  memset(&flags, 0, sizeof(flags));
  flags.check = LZMA_CHECK_CRC64;
  out.resize(LZMA_STREAM_HEADER_SIZE);

  if (lzma_stream_header_encode(&flags, out.data()) != LZMA_OK)
    out.clear();
}

bool XzStream::add(const XzBlock &block, std::string &error) {
  if (!impl->index ||
      lzma_index_append(impl->index, nullptr, block.unpaddedSize,
                        block.uncompressedSize) != LZMA_OK) {
    error = "cannot add a block to the xz index";
    return false;
  }

  return true;
}

bool XzStream::trailer(std::vector<uint8_t> &out, std::string &error) {
  if (!impl->index) {
    error = "out of memory";
    return false;
  }

  const size_t indexSize = static_cast<size_t>(lzma_index_size(impl->index));
  out.resize(indexSize + LZMA_STREAM_HEADER_SIZE);
  size_t position = 0;

  if (lzma_index_buffer_encode(impl->index, out.data(), &position,
                               indexSize) != LZMA_OK ||
      position != indexSize) {
    error = "cannot write the xz index";
    return false;
  }

  lzma_stream_flags flags;
  memset(&flags, 0, sizeof(flags));
  flags.check = LZMA_CHECK_CRC64;
  flags.backward_size = indexSize;

  if (lzma_stream_footer_encode(&flags, out.data() + indexSize) != LZMA_OK) {
    error = "cannot write the xz footer";
    return false;
  }

  return true;
}

struct XzEncoder::Impl {
  Impl() : stream(), sink(nullptr), started(false) {}

  ~Impl() {
    if (started)
      lzma_end(&stream);
  }

  // Runs the encoder until it has used up the input or, with LZMA_FINISH,
  // ended the stream, and sends what it wrote to the sink.
  bool run(lzma_action action, std::string &error) {
    for (;;) {
      stream.next_out = buffer.data();
      stream.avail_out = buffer.size();
      lzma_ret code = lzma_code(&stream, action);
      size_t produced = buffer.size() - stream.avail_out;

      if (produced != 0 && !sink->write(buffer.data(), produced)) {
        error = "cannot write the compressed data";
        return false;
      }

      if (code == LZMA_STREAM_END)
        return true;

      if (code != LZMA_OK) {
        error = describe(code);
        return false;
      }

      // A full output buffer means that there may be more to write.
      if (action == LZMA_RUN && stream.avail_in == 0 && stream.avail_out != 0)
        return true;
    }
  }

  lzma_stream stream;
  Sink *sink;
  bool started;
  std::vector<uint8_t> buffer;
};

XzEncoder::XzEncoder() : impl(new Impl()) {}

XzEncoder::~XzEncoder() {}

bool XzEncoder::begin(const XzEncoderOptions &options, Sink &sink,
                      std::string &error) {
  lzma_options_lzma lzma;

  if (impl->started || options.level < 0 || options.level > 9 ||
      options.threads < 1) {
    error = "invalid xz encoder options";
    return false;
  }

  if (lzma_lzma_preset(&lzma, static_cast<uint32_t>(options.level))) {
    error = "invalid xz compression level";
    return false;
  }

  lzma_filter filters[2];
  filters[0].id = LZMA_FILTER_LZMA2;
  filters[0].options = &lzma;
  filters[1].id = LZMA_VLI_UNKNOWN;
  filters[1].options = nullptr;

  // Value-initialized: the reserved members must be zero.
  lzma_mt mt = lzma_mt();
  mt.threads = options.threads;
  mt.block_size = options.blockSize != 0 ? options.blockSize
                                         : lzma_mt_block_size(filters);
  mt.filters = filters;
  mt.check = LZMA_CHECK_CRC64;

  lzma_ret code = lzma_stream_encoder_mt(&impl->stream, &mt);

  if (code != LZMA_OK) {
    error = describe(code);
    return false;
  }

  impl->started = true;
  impl->sink = &sink;
  impl->buffer.resize(256 * 1024);
  return true;
}

bool XzEncoder::write(const uint8_t *data, size_t size, std::string &error) {
  if (!impl->started) {
    error = "the xz encoder is not started";
    return false;
  }

  if (size == 0)
    return true;

  impl->stream.next_in = data;
  impl->stream.avail_in = size;
  return impl->run(LZMA_RUN, error);
}

bool XzEncoder::finish(std::string &error) {
  if (!impl->started) {
    error = "the xz encoder is not started";
    return false;
  }

  impl->stream.next_in = nullptr;
  impl->stream.avail_in = 0;
  bool ok = impl->run(LZMA_FINISH, error);
  lzma_end(&impl->stream);
  impl->started = false;
  return ok;
}

} // namespace compress
