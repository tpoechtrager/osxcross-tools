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

#include "common/formats/compress/bzip2.h"

#include <bzlib.h>

#include <algorithm>
#include <climits>
#include <cstring>
#include <vector>

namespace compress {

namespace {

const size_t InputSize = 64u << 10;
const size_t OutputSize = 64u << 10;

const char *describe(int result) {
  return result == BZ_DATA_ERROR_MAGIC ? "not a bzip2 stream"
         : result == BZ_MEM_ERROR      ? "out of memory"
                                       : "corrupt bzip2 data";
}

// "BZh" and the block size '1' to '9'.
bool startsStream(const uint8_t *bytes) {
  return memcmp(bytes, "BZh", 3) == 0 && bytes[3] >= '1' && bytes[3] <= '9';
}

} // unnamed namespace

bool decodeBzip2(const uint8_t *in, size_t inSize, uint8_t *out,
                 size_t outCapacity, size_t &outSize, std::string &error) {
  size_t inPos = 0;
  size_t outPos = 0;
  outSize = 0;

#if SIZE_MAX > UINT_MAX
  if (inSize > UINT_MAX || outCapacity > UINT_MAX) {
    error = "bzip2 buffer too large";
    return false;
  }
#endif

  for (;;) {
    bz_stream stream;
    memset(&stream, 0, sizeof(stream));

    if (BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK) {
      error = "out of memory";
      return false;
    }

    stream.next_in =
        reinterpret_cast<char *>(const_cast<uint8_t *>(in)) + inPos;
    stream.avail_in = static_cast<unsigned>(inSize - inPos);
    stream.next_out = reinterpret_cast<char *>(out) + outPos;
    stream.avail_out = static_cast<unsigned>(outCapacity - outPos);
    int result;

    do {
      result = BZ2_bzDecompress(&stream);
    } while (result == BZ_OK && stream.avail_in != 0 && stream.avail_out != 0);

    inPos = inSize - stream.avail_in;
    outPos = outCapacity - stream.avail_out;
    BZ2_bzDecompressEnd(&stream);
    outSize = outPos;

    if (result == BZ_OK) {
      error = inPos == inSize ? "truncated bzip2 data" : "output too large";
      return false;
    }

    if (result != BZ_STREAM_END) {
      error = describe(result);
      return false;
    }

    if (inSize - inPos < 4 || !startsStream(in + inPos))
      return true;
  }
}

bool encodeBzip2(int blockSize, const uint8_t *in, size_t inSize,
                 std::vector<uint8_t> &out, std::string &error) {
  out.clear();

  if (blockSize < 1 || blockSize > 9) {
    error = "invalid bzip2 block size";
    return false;
  }

  // The bound of libbz2: 1% more than the input and 600 bytes.
  const uint64_t capacity = static_cast<uint64_t>(inSize) + inSize / 100 + 600;

  if (capacity > UINT_MAX) {
    error = "bzip2 buffer too large";
    return false;
  }

  out.resize(static_cast<size_t>(capacity));
  unsigned outSize = static_cast<unsigned>(capacity);
  // libbz2 does not write to the input, but takes it as char *, and refuses a
  // null pointer for an empty one.
  static const uint8_t Empty = 0;

  if (inSize == 0)
    in = &Empty;

  const int result = BZ2_bzBuffToBuffCompress(
      reinterpret_cast<char *>(out.data()), &outSize,
      reinterpret_cast<char *>(const_cast<uint8_t *>(in)),
      static_cast<unsigned>(inSize), blockSize, 0, 0);

  if (result != BZ_OK) {
    out.clear();
    error = result == BZ_MEM_ERROR ? "out of memory"
                                   : "cannot compress with bzip2";
    return false;
  }

  out.resize(outSize);
  return true;
}

Bzip2Stream::Bzip2Stream(int blockSize, Sink &output)
    : output(output), stream(nullptr), buffer(OutputSize) {
  if (blockSize < 1 || blockSize > 9) {
    failure = "invalid bzip2 block size";
    return;
  }

  bz_stream *state = new bz_stream;
  memset(state, 0, sizeof(*state));

  if (BZ2_bzCompressInit(state, blockSize, 0, 0) != BZ_OK) {
    delete state;
    failure = "out of memory";
    return;
  }

  stream = state;
}

Bzip2Stream::~Bzip2Stream() {
  if (stream != nullptr) {
    bz_stream *state = static_cast<bz_stream *>(stream);
    BZ2_bzCompressEnd(state);
    delete state;
  }
}

bool Bzip2Stream::run(const uint8_t *data, size_t size, bool last) {
  bz_stream *state = static_cast<bz_stream *>(stream);
  // libbz2 does not write to the input.
  state->next_in = reinterpret_cast<char *>(const_cast<uint8_t *>(data));
  state->avail_in = static_cast<unsigned>(size);

  for (;;) {
    state->next_out = reinterpret_cast<char *>(buffer.data());
    state->avail_out = static_cast<unsigned>(buffer.size());
    const int result = BZ2_bzCompress(state, last ? BZ_FINISH : BZ_RUN);

    if (result != BZ_RUN_OK && result != BZ_FINISH_OK &&
        result != BZ_STREAM_END) {
      failure = "cannot compress with bzip2";
      return false;
    }

    const size_t produced = buffer.size() - state->avail_out;

    if (produced != 0 && !output.write(buffer.data(), produced)) {
      failure = "cannot write the output";
      return false;
    }

    if (result == BZ_STREAM_END || (!last && state->avail_in == 0))
      return true;
  }
}

bool Bzip2Stream::write(const uint8_t *data, size_t size) {
  // In pieces that fit avail_in.
  while (failure.empty() && size != 0) {
    const size_t take = std::min<size_t>(size, 1u << 20);

    if (!run(data, take, /*last=*/false))
      return false;

    data += take;
    size -= take;
  }

  return failure.empty();
}

bool Bzip2Stream::finish(std::string &error) {
  if (failure.empty() && run(nullptr, 0, /*last=*/true))
    return true;

  error = failure;
  return false;
}

namespace {

// The state of decodeBzip2Stream().
class StreamDecoder {
public:
  StreamDecoder(StreamInput &input, Sink &output)
      : input(input), output(output), inputBuffer(InputSize),
        outputBuffer(OutputSize), begin(0), end(0), inputDone(false) {}

  bool run(std::string &error);

private:
  // Reads more input behind the bytes that are left. False at the end of
  // the input, or with 'error' set if reading fails.
  bool fill(std::string &error, bool &failed) {
    if (inputDone)
      return false;

    if (begin != 0) {
      memmove(inputBuffer.data(), inputBuffer.data() + begin, end - begin);
      end -= begin;
      begin = 0;
    }

    size_t count = 0;

    if (!input.read(inputBuffer.data() + end, inputBuffer.size() - end, count,
                    error)) {
      inputDone = failed = true;

      if (error.empty())
        error = "cannot read the bzip2 data";

      return false;
    }

    end += count;

    if (count == 0)
      inputDone = true;

    return count != 0;
  }

  StreamInput &input;
  Sink &output;
  std::vector<uint8_t> inputBuffer;
  std::vector<uint8_t> outputBuffer;
  size_t begin;
  size_t end;
  bool inputDone;
};

bool StreamDecoder::run(std::string &error) {
  for (bool first = true;; first = false) {
    // Another stream follows if the next four bytes start one; the first
    // stream must be there.
    bool failed = false;

    while (end - begin < 4 && fill(error, failed)) {
    }

    if (failed)
      return false;

    if (!first &&
        (end - begin < 4 || !startsStream(inputBuffer.data() + begin)))
      return true;

    bz_stream stream;
    memset(&stream, 0, sizeof(stream));

    if (BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK) {
      error = "out of memory";
      return false;
    }

    int result = BZ_OK;

    while (result == BZ_OK) {
      if (begin == end && !fill(error, failed)) {
        BZ2_bzDecompressEnd(&stream);

        if (!failed)
          error = "truncated bzip2 data";

        return false;
      }

      stream.next_in = reinterpret_cast<char *>(inputBuffer.data()) + begin;
      stream.avail_in = static_cast<unsigned>(end - begin);

      // Decode what is in the buffer; the output buffer is written
      // whenever it is full.
      do {
        stream.next_out = reinterpret_cast<char *>(outputBuffer.data());
        stream.avail_out = static_cast<unsigned>(outputBuffer.size());
        result = BZ2_bzDecompress(&stream);
        const size_t produced = outputBuffer.size() - stream.avail_out;

        if ((result == BZ_OK || result == BZ_STREAM_END) && produced != 0 &&
            !output.write(outputBuffer.data(), produced)) {
          BZ2_bzDecompressEnd(&stream);
          error = "cannot write the decoded data";
          return false;
        }
      } while (result == BZ_OK && stream.avail_out == 0);

      begin = end - stream.avail_in;
    }

    BZ2_bzDecompressEnd(&stream);

    if (result != BZ_STREAM_END) {
      error = describe(result);
      return false;
    }
  }
}

} // unnamed namespace

bool decodeBzip2Stream(StreamInput &input, Sink &output, std::string &error) {
  StreamDecoder decoder(input, output);
  return decoder.run(error);
}

} // namespace compress
