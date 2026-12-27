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


#include "common/formats/compress/zlib.h"

#include <algorithm>

#include "common/formats/compress/gzip.h"

#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

Bytes bytes(const std::string &text) { return Bytes(text.begin(), text.end()); }

compress::ZlibResult decode(const Bytes &input, size_t capacity,
                            Bytes &output, std::string &error) {
  output.assign(capacity, 0);
  size_t size = 0;
  compress::ZlibResult result = compress::decodeZlib(
      input.data(), input.size(), output.data(), output.size(), size, error);
  output.resize(size);
  return result;
}

// "hello" as a zlib stream, with the Adler-32 of "hello" (062c0215).
const uint8_t Hello[] = {0x78, 0x9c, 0xcb, 0x48, 0xcd, 0xc9, 0xc9,
                         0x07, 0x00, 0x06, 0x2c, 0x02, 0x15};

// The input of decodeZlibStream() from memory, in pieces of a given size.
class PieceInput : public compress::StreamInput {
public:
  PieceInput(const Bytes &data, size_t piece)
      : data(data), piece(piece), pos(0) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &) override {
    count = std::min(std::min(piece, capacity), data.size() - pos);
    std::copy(data.begin() + pos, data.begin() + pos + count, buffer);
    pos += count;
    return true;
  }

private:
  const Bytes &data;
  size_t piece;
  size_t pos;
};

class FailingInput : public compress::StreamInput {
public:
  FailingInput() : calls(0) {}

  bool read(uint8_t *buffer, size_t, size_t &count,
            std::string &error) override {
    if (calls++ == 0) {
      count = 2;
      buffer[0] = 0x78;
      buffer[1] = 0x9c;
      return true;
    }

    error = "disk on fire";
    return false;
  }

  int calls;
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
  const bool ok = compress::decodeZlibStream(source, sink, error);
  output = sink.bytes;
  return ok;
}

// The Adler-32 of RFC 1950.
uint32_t adler32(const Bytes &data) {
  uint32_t a = 1, b = 0;

  for (uint8_t byte : data) {
    a = (a + byte) % 65521;
    b = (b + a) % 65521;
  }

  return b << 16 | a;
}

// A zlib stream of 'data': the deflate data of a gzip member of the encoder
// between a zlib header and an Adler-32 computed here.
Bytes zlibOf(const Bytes &data) {
  Bytes member;
  std::string error;
  REQUIRE(compress::encodeGzipBlock(6, data.data(), data.size(), member,
                                    error));
  Bytes out = {0x78, 0x9c};
  out.insert(out.end(), member.begin() + 10, member.end() - 8);
  const uint32_t sum = adler32(data);

  for (int shift = 24; shift >= 0; shift -= 8)
    out.push_back(static_cast<uint8_t>(sum >> shift));

  return out;
}

} // unnamed namespace

// The cases are written by scripts/gen-fixtures.py. The expected output is
// that of Python's zlib. "damaged-" cases are good streams with one change,
// where zlib decides if it is still valid. The raw deflate cases of the same
// directory are not used: the tool decodes only zlib streams.
TEST("zlib agrees with Python's zlib on the fixtures") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("inflate")) {
    if (entry.format != "zlib")
      continue;

    ut::Context context(entry.name);
    Bytes output;
    std::string error;
    compress::ZlibResult result =
        decode(entry.input, entry.expected.size() + 1, output, error);
    CHECK_EQ(result == compress::ZLIB_OK, entry.ok);

    if (entry.ok)
      CHECK(output == entry.expected);
    else
      CHECK(!error.empty());

    checked++;
  }

  CHECK(checked > 50);
}

TEST("zlib tells the bytes of the stream, also without the zlib header") {
  Bytes data(Hello, Hello + sizeof(Hello));
  data.push_back(0x55);
  Bytes out(5);
  size_t size = 0, used = 0;
  std::string error;
  CHECK_EQ(compress::decodeZlib(data.data(), data.size(), out.data(),
                                out.size(), size, error, &used),
           compress::ZLIB_OK);
  CHECK_EQ(used, sizeof(Hello));
  CHECK_EQ(compress::decodeDeflate(data.data() + 2, data.size() - 2,
                                   out.data(), out.size(), size, error, &used),
           compress::ZLIB_OK);
  CHECK_EQ(used, sizeof(Hello) - 6);
  CHECK_EQ(std::string(out.begin(), out.end()), "hello");
  CHECK_EQ(compress::decodeDeflate(data.data() + 2, 2, out.data(), out.size(),
                                   size, error),
           compress::ZLIB_FAILED);
  CHECK_EQ(compress::decodeDeflate(data.data() + 2, data.size() - 2,
                                   out.data(), 4, size, error),
           compress::ZLIB_TOO_LARGE);
}

TEST("zlib ignores the bytes after the stream") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("inflate")) {
    if (entry.format != "zlib" || !entry.ok ||
        entry.name.find("damaged") == 0 || entry.input.size() > 5000)
      continue;

    ut::Context context(entry.name);
    Bytes padded = entry.input;
    const char *tail = "TAIL-AFTER-THE-STREAM";
    padded.insert(padded.end(), tail, tail + 21);
    Bytes output;
    std::string error;
    REQUIRE(decode(padded, entry.expected.size(), output, error) ==
            compress::ZLIB_OK);
    CHECK(output == entry.expected);
    checked++;
  }

  CHECK(checked > 20);
}

TEST("zlib of a hand made stream, and the reasons for its failures") {
  Bytes good(Hello, Hello + sizeof(Hello));
  Bytes output;
  std::string error;
  REQUIRE(decode(good, 5, output, error) == compress::ZLIB_OK);
  CHECK(output == bytes("hello"));

  // The output buffer is one byte too small.
  CHECK(decode(good, 4, output, error) == compress::ZLIB_TOO_LARGE);
  CHECK_CONTAINS(error, "too large");

  // A wrong Adler-32.
  Bytes bad = good;
  bad[12] ^= 1;
  CHECK(decode(bad, 100, output, error) == compress::ZLIB_FAILED);
  CHECK_CONTAINS(error, "checksum");

  // Corrupt data: a block of type 3.
  bad = good;
  bad[2] = 0x07;
  CHECK(decode(bad, 100, output, error) == compress::ZLIB_FAILED);
  CHECK_CONTAINS(error, "corrupt");

  // Truncated at every length: the error is never empty.
  for (size_t size = 0; size < good.size(); size++) {
    ut::Context context("truncated to " + std::to_string(size));
    Bytes cut(good.begin(), good.begin() + size);
    CHECK(decode(cut, 100, output, error) != compress::ZLIB_OK);
    CHECK(!error.empty());
  }

  // Nothing at all, with an output buffer of no size.
  size_t size = 0;
  CHECK(compress::decodeZlib(nullptr, 0, nullptr, 0, size, error) ==
        compress::ZLIB_FAILED);
}

TEST("zlib rejects invalid headers") {
  struct Row {
    const char *name;
    uint8_t cmf;
    uint8_t flg;
    const char *message;
  };
  const Row rows[] = {
      {"compression method 9", 0x79, 0x9c - 0x01, "method"},
      {"window of 64 KiB", 0x88, 0x00, "method"},
      {"check bits", 0x78, 0x9d, "header"},
      {"preset dictionary", 0x78, 0xbb, "dictionary"},
  };

  for (const Row &row : rows) {
    ut::Context context(row.name);
    uint8_t flg = row.flg;

    // Fix the check bits where the row is about something else.
    if (std::string(row.message) != "header")
      flg = static_cast<uint8_t>(flg + (31 - ((row.cmf << 8 | flg) % 31)) % 31);

    const Bytes data = {row.cmf, flg, 0x03, 0x00, 0, 0, 0, 1};
    Bytes output;
    std::string error;
    CHECK(decode(data, 100, output, error) == compress::ZLIB_FAILED);
    CHECK_CONTAINS(error, row.message);
  }
}

// Every cut and every changed byte of the small fixtures: no failure without
// a reason, and no success with other data than the original (the Adler-32
// catches all of the changes in these sizes, except in the check bits of the
// header, which still decode to the same data).
TEST("zlib: every prefix fails and a changed byte is found or harmless") {
  const uint8_t changes[] = {0x01, 0x10, 0x80, 0xff};
  size_t tried = 0;

  for (const harness::Case &entry : harness::loadCases("inflate")) {
    if (entry.format != "zlib" || !entry.ok || entry.expected.empty() ||
        entry.input.size() > 300)
      continue;

    ut::Context context(entry.name);
    Bytes output;
    std::string error;

    for (size_t length = 0; length < entry.input.size(); length++) {
      Bytes cut(entry.input.begin(), entry.input.begin() + length);
      // libdeflate can run past the end of cut-off data and then report
      // too much output.
      CHECK(decode(cut, entry.expected.size() + 1, output, error) !=
            compress::ZLIB_OK);
      CHECK(!error.empty());
      tried++;
    }

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : changes) {
        Bytes input = entry.input;
        input[i] ^= change;

        if (decode(input, entry.expected.size() + 1, output, error) ==
            compress::ZLIB_OK)
          CHECK(output == entry.expected);
        else
          CHECK(!error.empty());

        tried++;
      }
    }
  }

  CHECK(tried > 1000);
}

TEST("zlib streams agree with Python on the fixtures, in any pieces") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("inflate")) {
    if (entry.format != "zlib")
      continue;

    for (size_t piece : {size_t(65536), size_t(1), size_t(7)}) {
      if (piece < 65536 && entry.input.size() > 20000)
        continue;

      ut::Context context(entry.name + ", pieces of " +
                          std::to_string(piece));
      Bytes output;
      std::string error;
      CHECK_EQ(decodeStream(entry.input, piece, output, error), entry.ok);

      if (entry.ok)
        CHECK(output == entry.expected);
      else
        CHECK(!error.empty());
    }

    checked++;
  }

  CHECK(checked > 50);
}

TEST("a zlib stream that is cut off fails at every length, and bytes after "
     "it are ignored") {
  const Bytes good(Hello, Hello + sizeof(Hello));
  Bytes output;
  std::string error;

  for (size_t length = 0; length < good.size(); length++) {
    ut::Context context("cut to " + std::to_string(length));
    const Bytes cut(good.begin(), good.begin() + length);
    CHECK(!decodeStream(cut, 3, output, error));
    CHECK(!error.empty());
    CHECK_NOT_CONTAINS(error, "gzip");
  }

  Bytes padded = good;
  padded.insert(padded.end(), {'T', 'A', 'I', 'L'});
  CHECK(decodeStream(padded, 4, output, error));
  CHECK(output == bytes("hello"));

  // A second zlib stream after the first is not read.
  Bytes two = good;
  two.insert(two.end(), good.begin(), good.end());
  CHECK(decodeStream(two, 64, output, error));
  CHECK(output == bytes("hello"));
}

TEST("zlib stream: the reasons name zlib") {
  Bytes good(Hello, Hello + sizeof(Hello));
  Bytes bad = good;
  Bytes output;
  std::string error;
  bad[12] ^= 1;
  CHECK(!decodeStream(bad, 100, output, error));
  CHECK_CONTAINS(error, "zlib");
  CHECK_CONTAINS(error, "checksum");

  bad = good;
  bad[1] = 0x9d;
  CHECK(!decodeStream(bad, 100, output, error));
  CHECK_CONTAINS(error, "invalid zlib header");

  bad = good;
  bad[0] = 0x79;
  bad[1] = 0x9c - 1;
  CHECK(!decodeStream(bad, 100, output, error));
  CHECK_CONTAINS(error, "method");
}

TEST("a large zlib stream is decoded in pieces") {
  Bytes data(3u << 20);
  uint32_t state = 7;

  for (size_t i = 0; i < data.size(); i++) {
    state = state * 1103515245u + 12345u;
    data[i] = static_cast<uint8_t>((state >> 16) % 7 == 0 ? (state >> 8)
                                                          : 'a' + (i / 13) % 5);
  }

  Bytes output;
  std::string error;
  const Bytes packed = zlibOf(data);
  REQUIRE(decodeStream(packed, 65536, output, error));
  CHECK(output == data);

  // The output stays below its limit: a stream that decodes to more than
  // the sink takes ends with the error of the output.
  PieceInput source(packed, 65536);
  FailingSink failing;
  CHECK(!compress::decodeZlibStream(source, failing, error));
  CHECK_CONTAINS(error, "cannot write");
}

TEST("decoding zlib reports a failing input") {
  FailingInput input;
  compress::MemorySink sink;
  std::string error;
  CHECK(!compress::decodeZlibStream(input, sink, error));
  CHECK_EQ(error, "disk on fire");
}


// encodeZlib() is checked with Python's zlib, which decodes the stream and
// compares the data.
TEST("encodeZlib makes streams that Python's zlib decodes") {
  harness::requirePython();
  const std::string dir = ut::tmpDir() + "/";
  std::string text;

  for (int i = 0; i < 5000; ++i)
    text += "<file id=\"" + std::to_string(i) + "\"/>\n";

  const std::vector<Bytes> inputs = {Bytes(), bytes("a"), bytes(text),
                                     Bytes(100000, 0x55)};

  for (size_t i = 0; i < inputs.size(); ++i) {
    for (int level : {1, 9, 12}) {
      ut::Context context(std::to_string(i) + "/" + std::to_string(level));
      Bytes encoded;
      std::string error;
      REQUIRE(compress::encodeZlib(level, inputs[i].data(), inputs[i].size(),
                                   encoded, error));
      CHECK_EQ(encoded[0], 0x78);
      CHECK_EQ(encoded[1], 0xda);
      REQUIRE(ut::writeFile(dir + "z.bin",
                            std::string(encoded.begin(), encoded.end())));
      REQUIRE(ut::writeFile(dir + "plain.bin",
                            std::string(inputs[i].begin(), inputs[i].end())));
      harness::runPython("import sys, zlib\n"
                         "d = zlib.decompressobj()\n"
                         "out = d.decompress(open('z.bin','rb').read())\n"
                         "assert d.eof and not d.unused_data\n"
                         "assert out == open('plain.bin','rb').read()\n");

      Bytes decoded;
      CHECK(decode(encoded, inputs[i].size(), decoded, error) ==
            compress::ZLIB_OK);
      CHECK(decoded == inputs[i]);
    }
  }

  Bytes encoded;
  std::string error;
  CHECK(!compress::encodeZlib(0, nullptr, 0, encoded, error));
  CHECK(!compress::encodeZlib(13, nullptr, 0, encoded, error));
}

TEST("zlib crc32Zeros gives the crc32 of zero bytes") {
  const Bytes zeros(70000, 0);

  for (uint32_t start : {0u, 1u, 0xdeadbeefu}) {
    for (size_t length : {0, 1, 2, 3, 63, 4096, 65537, 70000})
      CHECK_EQ(compress::crc32Zeros(start, length),
               compress::crc32(start, zeros.data(), length));
  }

  // Too long to compare with the bytes: in two halves.
  const uint64_t huge = uint64_t(1) << 62;
  CHECK_EQ(compress::crc32Zeros(compress::crc32Zeros(5, huge), huge + 3),
           compress::crc32Zeros(5, 2 * huge + 3));
}

// Python's zlib.crc32() is the reference.
TEST("zlib crc32 continues over pieces as Python's does") {
  Bytes data;

  for (int i = 0; i < 5000; ++i)
    data.push_back(static_cast<uint8_t>(i * 7 + i / 251));

  const ut::RunResult result = harness::runPython(
      "import zlib\n"
      "d = bytes((i * 7 + i // 251) & 255 for i in range(5000))\n"
      "print(zlib.crc32(d), zlib.crc32(b''))\n");
  const uint32_t whole = compress::crc32(0, data.data(), data.size());
  CHECK_EQ(std::to_string(whole) + " " +
               std::to_string(compress::crc32(0, data.data(), 0)) + "\n",
           result.out);
  CHECK_EQ(compress::crc32(compress::crc32(0, data.data(), 1234),
                           data.data() + 1234, data.size() - 1234),
           whole);
}
