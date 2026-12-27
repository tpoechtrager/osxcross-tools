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

#include "common/formats/compress/xz.h"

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

// The decoder of a thread. Initializing it again for the next stream keeps
// the dictionary buffer (liblzma reuses it when the size is the same), which
// saves an allocation of up to 64 MiB for each of the many small streams of
// a pbzx file.
struct ThreadDecoder {
  ThreadDecoder() : stream(LZMA_STREAM_INIT) {}
  ~ThreadDecoder() { lzma_end(&stream); }

  lzma_stream stream;
};

// One attempt to decode into a buffer of a fixed size. 'tooLarge' is set if
// the output did not fit.
bool decodeInto(const uint8_t *in, size_t inSize, uint8_t *out,
                size_t outCapacity, size_t &outSize, std::string &error,
                uint64_t memoryLimit, bool &tooLarge, bool prefix = false) {
  static thread_local ThreadDecoder decoder;
  lzma_stream &stream = decoder.stream;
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
    code = lzma_code(&stream, prefix ? LZMA_RUN : LZMA_FINISH);

    if (prefix && code == LZMA_OK &&
        (stream.avail_in == 0 || stream.avail_out == 0)) {
      outSize = outCapacity - stream.avail_out;
      return true;
    }
  } while (code == LZMA_OK);

  size_t outLeft = stream.avail_out;
  outSize = outCapacity - outLeft;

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

bool decodeXzPrefix(const uint8_t *in, size_t inSize, uint8_t *out,
                    size_t capacity, size_t &written, std::string &error) {
  bool tooLarge;
  return decodeInto(in, inSize, out, capacity, written, error,
                    DefaultXzMemoryLimit, tooLarge, /*prefix=*/true);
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

bool decodeXzStream(StreamInput &input, Sink &output, std::string &error,
                    bool allowLzma, uint64_t memoryLimit) {
  static const size_t BufferSize = 64u << 10;
  std::vector<uint8_t> in(BufferSize);
  std::vector<uint8_t> out(BufferSize);
  lzma_stream stream = LZMA_STREAM_INIT;
  const lzma_ret init =
      allowLzma ? lzma_auto_decoder(&stream, memoryLimit, LZMA_CONCATENATED)
                : lzma_stream_decoder(&stream, memoryLimit, LZMA_CONCATENATED);

  if (init != LZMA_OK) {
    error = describe(init);
    return false;
  }

  bool inputDone = false;
  lzma_ret code = LZMA_OK;
  stream.next_out = out.data();
  stream.avail_out = out.size();

  while (code == LZMA_OK) {
    if (stream.avail_in == 0 && !inputDone) {
      size_t count = 0;
      std::string reason;

      if (!input.read(in.data(), in.size(), count, reason)) {
        lzma_end(&stream);
        error = reason.empty() ? "cannot read the xz data" : reason;
        return false;
      }

      stream.next_in = in.data();
      stream.avail_in = count;
      inputDone = count == 0;
    }

    code = lzma_code(&stream, inputDone ? LZMA_FINISH : LZMA_RUN);

    // Write the output when the buffer is full, and at the end.
    if (stream.avail_out == 0 || code != LZMA_OK) {
      const size_t produced = out.size() - stream.avail_out;

      if (produced != 0 && !output.write(out.data(), produced)) {
        lzma_end(&stream);
        error = "cannot write the decoded data";
        return false;
      }

      stream.next_out = out.data();
      stream.avail_out = out.size();
    }
  }

  lzma_end(&stream);

  if (code == LZMA_STREAM_END)
    return true;

  error = describe(code);
  return false;
}

uint64_t xzBlockSize(int level) {
  lzma_options_lzma lzma;

  if (level < 0 || level > 9 ||
      lzma_lzma_preset(&lzma, static_cast<uint32_t>(level)))
    return 0;

  return std::min<uint64_t>(3ull * lzma.dict_size, 64ull << 20);
}

uint64_t xzEncoderMemory(int level) {
  lzma_options_lzma lzma;

  if (level < 0 || level > 9 ||
      lzma_lzma_preset(&lzma, static_cast<uint32_t>(level)))
    return 0;

  lzma_filter filters[2];
  filters[0].id = LZMA_FILTER_LZMA2;
  filters[0].options = &lzma;
  filters[1].id = LZMA_VLI_UNKNOWN;
  filters[1].options = nullptr;
  return lzma_raw_encoder_memusage(filters);
}

namespace {

// The block as lzma_block_buffer_encode() makes it, in one call.
bool encodeWhole(lzma_block &block, const uint8_t *data, size_t size,
                 XzBlock &result, std::string &error) {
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

// The same block, with the encoder fed in pieces so that the caller can see
// how far it is. This follows block_encode_normal() and
// block_buffer_encode() of liblzma (common/block_buffer_encoder.c): the
// header with the sizes, the LZMA2 data, padding to four bytes, the CRC64.
// The data of a block that does not fit the limit of liblzma (more than the
// same data in uncompressed LZMA2 chunks, which the encoder cannot reach by
// itself) is left to lzma_block_buffer_encode(); 'fits' is false then.
bool encodeInPieces(lzma_block &block, lzma_filter *filters,
                    const uint8_t *data, size_t size, XzBlock &result,
                    std::string &error, std::atomic<uint64_t> *consumed,
                    size_t step, bool &fits) {
  fits = true;
  // lzma2_bound(): LZMA2 chunks of at most 64 KiB, each with three bytes of
  // header, and the end marker.
  const uint64_t bound = size + ((size + 0xFFFF) / 0x10000) * 3 + 1;
  block.uncompressed_size = size;
  block.compressed_size = bound;
  lzma_ret code = lzma_block_header_size(&block);

  if (code != LZMA_OK) {
    error = describe(code);
    return false;
  }

  const size_t headerSize = block.header_size;
  const size_t checkSize = lzma_check_size(block.check);
  const size_t capacity = headerSize + static_cast<size_t>(bound) + 3 +
                          checkSize;
  std::unique_ptr<uint8_t[]> out(new uint8_t[capacity]);

  lzma_stream stream = LZMA_STREAM_INIT;
  code = lzma_raw_encoder(&stream, filters);

  if (code != LZMA_OK) {
    error = describe(code);
    return false;
  }

  stream.next_out = out.get() + headerSize;
  stream.avail_out = static_cast<size_t>(bound);
  size_t position = 0;
  size_t reported = 0;

  while (code == LZMA_OK) {
    const size_t piece = std::min(step, size - position);
    stream.next_in = data + position;
    stream.avail_in = piece;
    const lzma_action action =
        position + piece == size ? LZMA_FINISH : LZMA_RUN;

    // A piece is taken in full, or the output is full.
    do {
      code = lzma_code(&stream, action);
    } while (code == LZMA_OK && stream.avail_in != 0 && stream.avail_out != 0);

    position += piece - stream.avail_in;

    if (consumed != nullptr) {
      consumed->fetch_add(position - reported);
      reported = position;
    }

    if (code == LZMA_OK && stream.avail_out == 0)
      break; // the output limit: the data does not compress

    if (action == LZMA_RUN && code != LZMA_OK)
      break;
  }

  const size_t packed = static_cast<size_t>(bound) - stream.avail_out;
  lzma_end(&stream);

  if (code != LZMA_STREAM_END) {
    // What was counted is taken back; the block is counted when it is done.
    if (reported != 0)
      consumed->fetch_sub(reported);

    if (code == LZMA_OK || code == LZMA_BUF_ERROR) {
      fits = false;
      return false;
    }

    error = describe(code);
    return false;
  }

  consumed->fetch_add(size - reported);
  block.compressed_size = packed;
  code = lzma_block_header_encode(&block, out.get());

  if (code != LZMA_OK) {
    error = describe(code);
    return false;
  }

  size_t end = headerSize + packed;

  for (size_t i = packed; (i & 3) != 0; i++)
    out[end++] = 0;

  const uint64_t crc = lzma_crc64(data, size, 0);

  for (int i = 0; i < 8; i++)
    out[end++] = static_cast<uint8_t>(crc >> (8 * i));

  result.data.assign(out.get(), out.get() + end);
  result.unpaddedSize = lzma_block_unpadded_size(&block);
  result.uncompressedSize = size;
  return true;
}

} // unnamed namespace

bool encodeXzBlock(int level, const uint8_t *data, size_t size,
                   XzBlock &result, std::string &error,
                   std::atomic<uint64_t> *consumed, size_t step) {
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

  if (consumed == nullptr || step == 0) {
    if (!encodeWhole(block, data, size, result, error))
      return false;

    if (consumed != nullptr)
      consumed->fetch_add(size);
  } else {
    bool fits;

    if (!encodeInPieces(block, filters, data, size, result, error, consumed,
                        step, fits)) {
      if (fits)
        return false;

      // Incompressible data: liblzma writes it as uncompressed chunks.
      memset(&block, 0, sizeof(block));
      block.version = 0;
      block.check = LZMA_CHECK_CRC64;
      block.filters = filters;
      error.clear();

      if (!encodeWhole(block, data, size, result, error))
        return false;

      consumed->fetch_add(size);
    }
  }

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

bool encodeXz(int level, const uint8_t *data, size_t size,
              std::vector<uint8_t> &out, std::string &error) {
  XzBlock block;
  XzStream stream;
  std::vector<uint8_t> trailer;

  if (!encodeXzBlock(level, data, size, block, error) ||
      !stream.add(block, error) || !stream.trailer(trailer, error))
    return false;

  stream.header(out);

  if (out.empty()) {
    error = "cannot write an xz header";
    return false;
  }

  out.insert(out.end(), block.data.begin(), block.data.end());
  out.insert(out.end(), trailer.begin(), trailer.end());
  return true;
}

} // namespace compress
