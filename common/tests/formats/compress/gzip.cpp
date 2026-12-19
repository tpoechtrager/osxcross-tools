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

#include "common/formats/compress/gzip.h"

#include <algorithm>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// Data that compresses to something in between: runs of words.
Bytes sampleData(size_t size, unsigned seed) {
  Bytes data(size);
  uint32_t state = seed * 2654435761u + 1;

  for (size_t i = 0; i < size; i++) {
    state = state * 1103515245u + 12345u;
    data[i] = static_cast<uint8_t>((state >> 16) % 7 == 0 ? (state >> 8)
                                                          : 'a' + (i / 13) % 5);
  }

  return data;
}

// The members of the blocks of 'data', one after the other. The blocks are
// encoded in reverse order on purpose: the bytes must not depend on it.
Bytes members(const Bytes &data, int level, size_t blockSize) {
  std::vector<Bytes> parts((data.size() + blockSize - 1) / blockSize);

  for (size_t i = parts.size(); i-- > 0;) {
    size_t pos = i * blockSize;
    size_t size = std::min(blockSize, data.size() - pos);
    std::string error;
    REQUIRE(compress::encodeGzipBlock(level, data.data() + pos, size,
                                      parts[i], error));
  }

  Bytes out;

  for (const Bytes &part : parts)
    out.insert(out.end(), part.begin(), part.end());

  return out;
}

const std::vector<std::string> ToolEnv = {"PATH=/usr/bin:/bin:/usr/sbin"};

// True if the tool exists (a process that cannot start exits with 127).
bool runTool(const std::vector<std::string> &args, ut::RunResult &result) {
  result = ut::runProcess(args, ToolEnv);
  return !(result.exitCode == 127 || result.exitCode == -1);
}

} // unnamed namespace

TEST("gzip members have a fixed header and read back with Python") {
  harness::requirePython();
  const Bytes data = sampleData(300000, 1);
  const std::string packed = ut::tmpDir() + "/data.gz";
  const std::string original = ut::tmpDir() + "/data";

  for (int level = compress::GzipMinLevel; level <= compress::GzipMaxLevel;
       level++) {
    ut::Context context("level " + std::to_string(level));
    Bytes out = members(data, level, 100000);
    REQUIRE(util::writeFile(packed, out));
    REQUIRE(util::writeFile(original, data));
    harness::runPython(
        "import gzip, sys\n"
        "plain = gzip.decompress(open(sys.argv[1], 'rb').read())\n"
        "assert plain == open(sys.argv[2], 'rb').read()\n"
        "assert open(sys.argv[1], 'rb').read().count(b'\\x1f\\x8b\\x08\\x00"
        "\\x00\\x00\\x00\\x00') >= 3\n",
        {packed, original});

    // 3 members; each starts with magic, deflate, no flags, mtime 0, XFL
    // (4 for level 1, 2 for 8 and above, else 0) and OS 255.
    const uint8_t xfl = level < 2 ? 4 : level >= 8 ? 2 : 0;
    const uint8_t header[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, xfl, 0xff};
    REQUIRE(out.size() > 30);
    CHECK(std::equal(header, header + 10, out.begin()));
  }
}

TEST("gzip members read back with gzip and tar") {
  harness::requirePython();
  const std::string dir = ut::tmpDir();
  // A tar written by Python's tarfile, in blocks that cut inside entries.
  harness::runPython(
      "import io, os, random, sys, tarfile\n"
      "r = random.Random(5)\n"
      "with tarfile.open(sys.argv[1], 'w', format=tarfile.PAX_FORMAT) as t:\n"
      "    for i in range(60):\n"
      "        data = (b'line %d of the file\\n' % i) * r.randint(1, 3000)\n"
      "        info = tarfile.TarInfo('d/sub%d/file-%d' % (i % 4, i))\n"
      "        info.size = len(data)\n"
      "        t.addfile(info, io.BytesIO(data))\n",
      {dir + "/in.tar"});
  std::string tar;
  REQUIRE(ut::readFile(dir + "/in.tar", tar));
  const Bytes data(tar.begin(), tar.end());
  size_t checked = 0;

  for (int level : {1, 6, 9, 12}) {
    for (size_t block : {size_t(4096), size_t(70001), data.size()}) {
      ut::Context context("level " + std::to_string(level) + ", blocks of " +
                          std::to_string(block));
      const std::string path = dir + "/out.tar.gz";
      REQUIRE(util::writeFile(path, members(data, level, block)));
      ut::RunResult result;

      if (!runTool({"gzip", "-t", path}, result))
        return;

      CHECK_EQ(result.exitCode, 0);
      REQUIRE(runTool({"gzip", "-dc", path}, result));
      CHECK_EQ(result.exitCode, 0);
      CHECK(result.out == tar);

      if (runTool({"tar", "-tzf", path}, result)) {
        CHECK_EQ(result.exitCode, 0);
        CHECK_CONTAINS(result.out, "d/sub1/file-1\n");
        CHECK_CONTAINS(result.out, "d/sub3/file-59\n");
      }

      checked++;
    }
  }

  CHECK_EQ(checked, 12u);
}

TEST("gzip blocks give the same bytes for the same input and level") {
  const Bytes data = sampleData(200000, 2);

  for (int level = compress::GzipMinLevel; level <= compress::GzipMaxLevel;
       level++) {
    ut::Context context("level " + std::to_string(level));
    CHECK(members(data, level, 50000) == members(data, level, 50000));
  }

  // A member does not depend on the blocks before it.
  Bytes whole = members(data, 6, 50000);
  Bytes second = members(Bytes(data.begin() + 50000, data.begin() + 100000),
                         6, 50000);
  CHECK(std::search(whole.begin(), whole.end(), second.begin(),
                    second.end()) != whole.end());
}

TEST("gzip blocks: empty and tiny blocks, and invalid levels") {
  harness::requirePython();
  Bytes member;
  std::string error;

  for (size_t size : {size_t(0), size_t(1), size_t(2), size_t(31)}) {
    ut::Context context("size " + std::to_string(size));
    const Bytes data = sampleData(size, 3);
    REQUIRE(compress::encodeGzipBlock(6, data.data(), size, member, error));
    const std::string path = ut::tmpDir() + "/tiny.gz";
    REQUIRE(util::writeFile(path, member));
    harness::runPython(
        "import gzip, sys\n"
        "plain = gzip.decompress(open(sys.argv[1], 'rb').read())\n"
        "assert len(plain) == int(sys.argv[2])\n",
        {path, std::to_string(size)});

    if (size == 0)
      CHECK(member.size() < 32);
  }

  // An empty member in the middle of a stream is fine.
  Bytes a = sampleData(100, 4);
  Bytes all;
  Bytes part;
  REQUIRE(compress::encodeGzipBlock(6, a.data(), a.size(), part, error));
  all.insert(all.end(), part.begin(), part.end());
  REQUIRE(compress::encodeGzipBlock(6, nullptr, 0, part, error));
  all.insert(all.end(), part.begin(), part.end());
  REQUIRE(compress::encodeGzipBlock(6, a.data(), a.size(), part, error));
  all.insert(all.end(), part.begin(), part.end());
  const std::string path = ut::tmpDir() + "/middle.gz";
  REQUIRE(util::writeFile(path, all));
  harness::runPython(
      "import gzip, sys\n"
      "assert len(gzip.decompress(open(sys.argv[1], 'rb').read())) == 200\n",
      {path});

  for (int level : {-1, 0, 13, 100}) {
    ut::Context context("level " + std::to_string(level));
    member.assign(5, 1);
    CHECK(!compress::encodeGzipBlock(level, a.data(), a.size(), member,
                                     error));
    CHECK(member.empty());
    CHECK(!error.empty());
  }
}

TEST("gzip blocks can be encoded by several threads at once") {
  // The members are the same as those of one thread; run under the
  // sanitizers, this finds shared state.
  const Bytes data = sampleData(400000, 5);
  const Bytes expected = members(data, 9, 50000);
  Bytes outputs[8];
  platform::Thread threads[8];

  for (size_t t = 0; t < 8; t++) {
    threads[t].start([&data, &outputs, t]() {
      Bytes out;

      for (size_t pos = 0; pos < data.size(); pos += 50000) {
        Bytes part;
        std::string error;
        size_t size = std::min<size_t>(50000, data.size() - pos);

        if (!compress::encodeGzipBlock(9, data.data() + pos, size, part,
                                       error))
          return;

        out.insert(out.end(), part.begin(), part.end());
      }

      outputs[t] = out;
    });
  }

  for (size_t t = 0; t < 8; t++)
    threads[t].join();

  for (const Bytes &out : outputs)
    CHECK(out == expected);
}
