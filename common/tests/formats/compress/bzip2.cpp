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

#include <algorithm>
#include <climits>
#include <cstring>

#include "common/base/util/file.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// bz2.compress(b"hello bzip2 hello bzip2 hello bzip2", 1) of Python.
const uint8_t Hello[] = {
    0x42, 0x5a, 0x68, 0x31, 0x31, 0x41, 0x59, 0x26, 0x53, 0x59, 0x69, 0xef,
    0x16, 0x10, 0x00, 0x00, 0x07, 0x19, 0x80, 0x40, 0x00, 0x10, 0x00, 0x12,
    0x64, 0xc0, 0x10, 0x20, 0x00, 0x21, 0xb5, 0x4d, 0xa9, 0xa6, 0x9e, 0x84,
    0x00, 0xc3, 0x0a, 0x5f, 0x19, 0xe1, 0xd2, 0x86, 0x11, 0x10, 0x86, 0x8b,
    0xb9, 0x22, 0x9c, 0x28, 0x48, 0x34, 0xf7, 0x8b, 0x08, 0x00
};

const char HelloText[] = "hello bzip2 hello bzip2 hello bzip2";

Bytes helloBytes() { return Bytes(Hello, Hello + sizeof(Hello)); }

Bytes textBytes() {
  return Bytes(HelloText, HelloText + strlen(HelloText));
}

class PieceInput : public compress::StreamInput {
public:
  PieceInput(const Bytes &data, size_t piece)
      : data(data), piece(piece), pos(0), failAt(data.size() + 1) {}

  void failAfter(size_t bytes) { failAt = bytes; }

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &error) override {
    if (pos >= failAt) {
      error = "disk on fire";
      return false;
    }

    count = std::min(std::min(piece, capacity), data.size() - pos);
    std::copy(data.begin() + pos, data.begin() + pos + count, buffer);
    pos += count;
    return true;
  }

private:
  const Bytes &data;
  size_t piece;
  size_t pos;
  size_t failAt;
};

class FailingSink : public compress::Sink {
public:
  bool write(const uint8_t *, size_t) override { return false; }
};

bool decodeStream(const Bytes &input, size_t piece, Bytes &output,
                  std::string &error) {
  PieceInput source(input, piece);
  compress::MemorySink sink;
  error.clear();
  const bool ok = compress::decodeBzip2Stream(source, sink, error);
  output = sink.bytes;
  return ok;
}

bool decodeBuffer(const Bytes &input, size_t capacity, Bytes &output,
                  std::string &error) {
  output.assign(capacity, 0);
  size_t size = 0;
  const bool ok = compress::decodeBzip2(input.data(), input.size(),
                                        output.data(), output.size(), size,
                                        error);
  output.resize(size);
  return ok;
}

} // unnamed namespace

#if SIZE_MAX > UINT_MAX
TEST("bzip2 rejects lengths that do not fit in libbz2 counters") {
  uint8_t out[100];
  size_t written;
  std::string error;
  const size_t extra = static_cast<size_t>(UINT_MAX) + 1;
  CHECK(!compress::decodeBzip2(Hello, extra + sizeof(Hello), out,
                               sizeof(out), written, error));
  CHECK_EQ(written, 0u);
  CHECK(!compress::decodeBzip2(Hello, sizeof(Hello), out,
                               extra + sizeof(out), written, error));
  CHECK_EQ(written, 0u);
}
#endif

TEST("bzip2 buffer decoding: one stream, several, trailing bytes, limits") {
  Bytes output;
  std::string error;
  REQUIRE(decodeBuffer(helloBytes(), 100, output, error));
  CHECK(output == textBytes());

  Bytes two = helloBytes();
  two.insert(two.end(), Hello, Hello + sizeof(Hello));
  REQUIRE(decodeBuffer(two, 100, output, error));
  CHECK_EQ(output.size(), 2 * textBytes().size());

  Bytes tail = helloBytes();
  tail.insert(tail.end(), {'T', 'A', 'I', 'L'});
  REQUIRE(decodeBuffer(tail, 100, output, error));
  CHECK(output == textBytes());

  CHECK(!decodeBuffer(helloBytes(), 10, output, error));
  CHECK_CONTAINS(error, "too large");
  CHECK(!decodeBuffer(Bytes(Hello, Hello + 20), 100, output, error));
  CHECK_CONTAINS(error, "truncated");
  Bytes bad = helloBytes();
  bad[0] = 'X';
  CHECK(!decodeBuffer(bad, 100, output, error));
  CHECK_CONTAINS(error, "not a bzip2");
}

TEST("bzip2 streams decode in any pieces and several streams in a row") {
  Bytes output;
  std::string error;

  for (size_t piece : {size_t(1), size_t(3), size_t(65536)}) {
    ut::Context context("pieces of " + std::to_string(piece));
    REQUIRE(decodeStream(helloBytes(), piece, output, error));
    CHECK(output == textBytes());

    Bytes two = helloBytes();
    two.insert(two.end(), Hello, Hello + sizeof(Hello));
    REQUIRE(decodeStream(two, piece, output, error));
    Bytes expected = textBytes();
    expected.insert(expected.end(), expected.begin(),
                    expected.begin() + textBytes().size());
    CHECK(output == expected);

    // Bytes that do not start a stream are ignored, also a start that is
    // cut off.
    for (const char *tail : {"TAIL", "BZ", "BZh", "BZh0", "BZh9x"}) {
      ut::Context tailContext(std::string("tail ") + tail);
      Bytes padded = helloBytes();
      padded.insert(padded.end(), tail, tail + strlen(tail));
      CHECK(decodeStream(padded, piece, output, error) ||
            std::string(tail) == "BZh9x");
    }
  }
}

TEST("a bzip2 stream that is cut off or changed fails with a reason") {
  Bytes output;
  std::string error;
  const Bytes good = helloBytes();

  for (size_t length = 0; length < good.size(); length++) {
    ut::Context context("cut to " + std::to_string(length));
    const Bytes cut(good.begin(), good.begin() + length);
    CHECK(!decodeStream(cut, 5, output, error));
    CHECK(!error.empty());
  }

  // The block CRC and the stream CRC.
  for (size_t at : {size_t(12), good.size() - 3}) {
    Bytes bad = good;
    bad[at] ^= 0x10;
    CHECK(!decodeStream(bad, 64, output, error));
    CHECK(!error.empty());
  }

  Bytes noise = good;
  noise[0] = 'X';
  CHECK(!decodeStream(noise, 64, output, error));
  CHECK_CONTAINS(error, "not a bzip2");
  CHECK(!decodeStream(Bytes(), 64, output, error));
}

TEST("bzip2 streams report a failing input and a failing output") {
  const Bytes good = helloBytes();
  PieceInput input(good, 4);
  input.failAfter(8);
  compress::MemorySink sink;
  std::string error;
  CHECK(!compress::decodeBzip2Stream(input, sink, error));
  CHECK_EQ(error, "disk on fire");

  PieceInput source(good, 64);
  FailingSink failing;
  error.clear();
  CHECK(!compress::decodeBzip2Stream(source, failing, error));
  CHECK_CONTAINS(error, "cannot write");
}

TEST("a large bzip2 stream of several blocks is decoded in pieces") {
  // 2.5 MB at level 1 (blocks of 100 kB), made by Python's bz2 module.
  harness::requirePython();
  const std::string path = ut::tmpDir() + "/large.bz2";
  const std::string original = ut::tmpDir() + "/large";
  harness::runPython(
      "import bz2, random, sys\n"
      "random.seed(5)\n"
      "data = bytes(random.choice(b'abcdefgh \\n') for _ in range(2500000))\n"
      "open(sys.argv[2], 'wb').write(data)\n"
      "open(sys.argv[1], 'wb').write(bz2.compress(data, 1) * 2)\n",
      {path, original});
  Bytes packed, data;
  REQUIRE(util::readFile(path, packed));
  REQUIRE(util::readFile(original, data));
  REQUIRE(packed.size() > 200000);
  Bytes expected = data;
  expected.insert(expected.end(), data.begin(), data.end());
  Bytes output;
  std::string error;
  REQUIRE(decodeStream(packed, 65536, output, error));
  CHECK(output == expected);
}

TEST("bzip2 encoding is read by Python and gives the same output twice") {
  harness::requirePython();
  // Empty, compressible, not compressible and more than one block of 100 kB.
  std::vector<Bytes> inputs;
  inputs.push_back(Bytes());
  inputs.push_back(Bytes(1u << 20, 'a'));
  Bytes noise(250000);
  uint32_t state = 1;

  for (uint8_t &byte : noise) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    byte = static_cast<uint8_t>(state >> 24);
  }

  inputs.push_back(noise);

  for (const Bytes &input : inputs) {
    Bytes encoded, again;
    std::string error;
    REQUIRE(compress::encodeBzip2(1, input.data(), input.size(), encoded,
                                  error));
    REQUIRE(compress::encodeBzip2(1, input.data(), input.size(), again, error));
    CHECK(encoded == again);
    const std::string packed = ut::tmpDir() + "/packed.bz2";
    const std::string plain = ut::tmpDir() + "/plain";
    REQUIRE(util::writeFile(packed, encoded));
    harness::runPython(
        "import bz2, sys\n"
        "data = open(sys.argv[1], 'rb').read()\n"
        "assert data[:4] == b'BZh1'\n"
        "open(sys.argv[2], 'wb').write(bz2.decompress(data))\n",
        {packed, plain});
    Bytes decoded;
    REQUIRE(util::readFile(plain, decoded));
    CHECK(decoded == input);
  }

  Bytes out;
  std::string error;
  CHECK(!compress::encodeBzip2(0, noise.data(), noise.size(), out, error));
  CHECK_EQ(error, "invalid bzip2 block size");
  CHECK(!compress::encodeBzip2(10, noise.data(), noise.size(), out, error));
}

TEST("Bzip2Stream writes a stream of any size") {
  std::vector<uint8_t> data(3u << 20);

  for (size_t i = 0; i < data.size(); ++i)
    data[i] = static_cast<uint8_t>(i * 31 + i / 100000);

  for (const size_t size : {size_t(0), size_t(1), data.size()}) {
    ut::Context context(std::to_string(size));
    compress::MemorySink packed;
    compress::Bzip2Stream stream(9, packed);
    std::string error;

    for (size_t done = 0; done < size;) {
      const size_t piece = std::min<size_t>(size - done, 1500001);
      REQUIRE(stream.write(data.data() + done, piece));
      done += piece;
    }

    REQUIRE(stream.finish(error));
    std::vector<uint8_t> output(size + 1);
    size_t used = 0;
    REQUIRE(compress::decodeBzip2(packed.bytes.data(), packed.bytes.size(),
                                  output.data(), output.size(), used, error));
    CHECK_EQ(used, size);
    CHECK(std::equal(data.begin(), data.begin() + size, output.begin()));
  }

  compress::MemorySink sink;
  compress::Bzip2Stream bad(10, sink);
  std::string error;
  CHECK(!bad.finish(error));
}
