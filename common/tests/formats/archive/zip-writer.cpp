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

#include "common/formats/archive/zip-writer.h"

#include <string>

#include "common/formats/archive/zip-reader.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

archive::MemorySource source(const std::string &text) {
  return archive::MemorySource(
      reinterpret_cast<const uint8_t *>(text.data()), text.size());
}

} // unnamed namespace

// Python's zipfile reads the archive: names, data, modes, times and the
// checksums.
TEST("Python reads a ZIP archive with files, directories and links") {
  harness::requirePython();
  compress::MemorySink sink;
  std::string error;
  std::string repeated(100000, 'x');
  std::string random;
  uint32_t state = 1;

  for (int i = 0; i < 100000; ++i) {
    state = state * 1103515245 + 12345;
    random += static_cast<char>(state >> 16);
  }

  // Above 1000 bytes, files are stored in pieces.
  for (size_t limit : {archive::ZipWriter::MaxCompressedSize,
                       static_cast<size_t>(1000)}) {
    sink.bytes.clear();
    archive::ZipWriter zip(sink, limit);
    const int64_t time = 1798329906; // 2026-12-27 00:05:06 UTC
    REQUIRE(zip.addDirectory("Payload", 0755, time, error));
    REQUIRE(zip.addDirectory("Payload/A.app", 0755, time, error));
    REQUIRE(zip.addFile("Payload/A.app/A", 0755, time, source(repeated),
                        error));
    REQUIRE(zip.addFile("Payload/A.app/r\xc3\xa4ndom", 0644, time,
                        source(random), error));
    REQUIRE(zip.addFile("Payload/A.app/empty", 0600, time, source(""), error));
    REQUIRE(zip.addSymlink("Payload/A.app/link", "A", time, error));
    REQUIRE(zip.finish(error));
    REQUIRE(ut::writeFile(ut::tmpDir() + "/z.zip",
                          std::string(sink.bytes.begin(), sink.bytes.end())));
    REQUIRE(ut::writeFile(ut::tmpDir() + "/random", random));
    harness::runPython(
        "import stat, zipfile\n"
        "z = zipfile.ZipFile('z.zip')\n"
        "assert z.testzip() is None\n"
        "assert z.namelist() == ['Payload/', 'Payload/A.app/', "
        "'Payload/A.app/A', 'Payload/A.app/r\\u00e4ndom', "
        "'Payload/A.app/empty', 'Payload/A.app/link'], z.namelist()\n"
        "mode = lambda n: z.getinfo(n).external_attr >> 16\n"
        "assert mode('Payload/') == stat.S_IFDIR | 0o755\n"
        "assert mode('Payload/A.app/A') == stat.S_IFREG | 0o755\n"
        "assert mode('Payload/A.app/empty') == stat.S_IFREG | 0o600\n"
        "assert stat.S_ISLNK(mode('Payload/A.app/link'))\n"
        "assert z.read('Payload/A.app/link') == b'A'\n"
        "assert z.read('Payload/A.app/A') == b'x' * 100000\n"
        "assert z.read('Payload/A.app/r\\u00e4ndom') == "
        "open('random', 'rb').read()\n"
        "assert z.getinfo('Payload/A.app/A').date_time == "
        "(2026, 12, 27, 0, 5, 6)\n");
  }

  // The first archive compresses the repeated data, and not the other.
  CHECK(sink.bytes.size() > 200000);
}

// The entries as Apple's ditto writes them, for Python and for ZipReader,
// with and without ZIP64 records.
TEST("a ZIP archive in the style of ditto") {
  harness::requirePython();
  std::string error;
  std::string large(20000, 'l');

  for (bool zip64 : {false, true}) {
    ut::Context context(zip64 ? "ZIP64" : "no ZIP64");
    compress::MemorySink sink;
    archive::ZipOptions options;
    options.dittoStyle = true;
    options.level = 0;

    if (zip64) {
      options.zip64Size = 5000;
      options.zip64Entries = 3;
    }

    archive::ZipWriter zip(sink, options);
    zip.setOwner(501, 20);
    const int64_t time = 1798329905; // odd
    REQUIRE(zip.addDirectory("d", 0755, time, error));
    REQUIRE(zip.addFile("d/large", 0644, time, source(large), error));
    REQUIRE(zip.addFile("d/a\\b", 0600, 0, source("x"), error));
    REQUIRE(zip.addFile("d/l\xc3\xa4", 04755, 5000000000LL, source(""),
                        error));
    REQUIRE(zip.addFile("d/l\xe4", 0644, time, source("y"), error));
    REQUIRE(zip.addSymlink("d/link", "large", time, error));
    REQUIRE(zip.finish(error));
    REQUIRE(ut::writeFile(ut::tmpDir() + "/z.zip",
                          std::string(sink.bytes.begin(), sink.bytes.end())));
    harness::runPython(
        "import struct, sys, time, zipfile\n"
        "ZIP64 = sys.argv[1] == '1'\n"
        "z = zipfile.ZipFile('z.zip')\n"
        "assert z.testzip() is None\n"
        "i = {e.filename: e for e in z.infolist()}\n"
        "assert list(i) == ['d/', 'd/large', 'd/a\\\\b', 'd/l\\u00e4', "
        "b'd/l\\xe4'.decode('cp437'), 'd/link'], list(i)\n"
        "assert z.read('d/large') == b'l' * 20000\n"
        "assert z.read('d/link') == b'large'\n"
        "assert all(e.create_system == 3 and e.create_version == 21 and "
        "e.internal_attr == 0 for e in i.values())\n"
        "assert i['d/'].external_attr == 0x41ed4000\n"
        "assert i['d/large'].external_attr == 0x81a44000\n"
        "assert i['d/link'].external_attr == 0xa1ed4000\n"
        "flags = [e.flag_bits for e in i.values()]\n"
        "assert flags == [0, 8, 8, 0x800, 8, 0], flags\n"
        "assert [e.compress_type for e in i.values()] == [0, 8, 8, 0, 8, 0]\n"
        "t = time.localtime(1798329906)\n"
        "assert i['d/large'].date_time == tuple(t[:6])\n"
        "assert i['d/a\\\\b'].date_time == (1980, 1, 1, 0, 0, 0) or "
        "time.timezone < 0\n"
        "assert i['d/l\\u00e4'].date_time == (1980, 1, 1, 0, 0, 0)\n"
        "data = open('z.zip', 'rb').read()\n"
        "def local(e):\n"
        "  h = struct.unpack_from('<IHHHHHIIIHH', data, e.header_offset)\n"
        "  extra = data[e.header_offset + 30 + h[9]:][:h[10]]\n"
        "  return h[1], h[6], h[7], h[8], extra\n"
        "version, crc, packed, size, extra = local(i['d/large'])\n"
        "assert extra[:16] == struct.pack('<HHIIHH', 0x5855, 12, "
        "1798329905, 1798329905, 501, 20), extra\n"
        "assert crc == 0\n"
        "assert local(i['d/link'])[4] == b''\n"
        "assert (b'PK\\x06\\x06' in data) == ZIP64\n"
        "assert version == (45 if ZIP64 else 20), version\n"
        "assert packed == (0xffffffff if ZIP64 else 0)\n"
        "assert local(i['d/'])[0] == 10\n",
        {zip64 ? "1" : "0"});

    const archive::MemorySource bytes(sink.bytes);
    archive::ZipReader reader;
    REQUIRE(reader.open(bytes, archive::ZipLimits(), error));
    CHECK(reader.gaps().empty());
    REQUIRE(reader.entries().size() == 6);

    for (const archive::ZipEntry &entry : reader.entries()) {
      compress::MemorySink data;
      CHECK(reader.read(entry, data, error));
    }

    CHECK(reader.entries()[1].mtime == 1798329905);
  }
}

TEST("names that a ZIP archive must not have") {
  compress::MemorySink sink;
  std::string error;
  archive::ZipWriter zip(sink);

  for (const char *name : {"", "/a", "a/", "a//b", "../a", "a/..", ".", "a\\b",
                           "a\xff"}) {
    ut::Context context(name);
    CHECK(!zip.addDirectory(name, 0755, 0, error));
  }

  REQUIRE(zip.addFile("f", 0644, 0, source("1"), error));
  REQUIRE(zip.addSymlink("l", "d", 0, error));
  REQUIRE(zip.addDirectory("d/e", 0755, 0, error));
  CHECK(!zip.addFile("f", 0644, 0, source("2"), error));
  CHECK(!zip.addFile("f/below", 0644, 0, source("2"), error));
  CHECK(!zip.addFile("l/below", 0644, 0, source("2"), error));
  CHECK(!zip.addFile("d", 0644, 0, source("2"), error));
  CHECK(!zip.addSymlink("x", "", 0, error));
  CHECK(zip.addDirectory("d", 0755, 0, error));
  REQUIRE(zip.finish(error));
  CHECK(!zip.addDirectory("z", 0755, 0, error));
  CHECK(!zip.finish(error));
}

// The extra field has 32 bits: signed before 1970, unsigned after 2038.
TEST("ZIP times before 1970 and after 2038") {
  const int64_t times[] = {-315619200, 2214000000LL, 5000000000LL};
  compress::MemorySink sink;
  std::string error;
  archive::ZipOptions options;
  options.dittoStyle = true;
  archive::ZipWriter zip(sink, options);
  REQUIRE(zip.addFile("old", 0644, times[0], source("x"), error));
  REQUIRE(zip.addFile("new", 0644, times[1], source("x"), error));
  REQUIRE(zip.addFile("far", 0644, times[2], source("x"), error));
  REQUIRE(zip.finish(error));

  const archive::MemorySource bytes(sink.bytes);
  archive::ZipReader reader;
  REQUIRE(reader.open(bytes, archive::ZipLimits(), error));
  REQUIRE(reader.entries().size() == 3);
  CHECK_EQ(reader.entries()[0].mtime, times[0]);
  CHECK_EQ(reader.entries()[1].mtime, times[1]);
  // Without the field, the DOS time counts, here that of 1980.
  CHECK(reader.entries()[2].mtime < 315532800 + 2 * 86400);
  CHECK(reader.entries()[2].mtime > 315532800 - 2 * 86400);
}

TEST("a ZIP64 local header and the central one need the same version") {
  harness::requirePython();
  compress::MemorySink sink;
  std::string error;
  archive::ZipOptions options;
  options.dittoStyle = true;
  options.zip64Size = 5000;
  archive::ZipWriter zip(sink, options);
  // Below the limit, but too close to it to be sure before compression.
  const std::string data(4500, '\0');
  REQUIRE(zip.addFile("near", 0644, 0, source(data), error));
  REQUIRE(zip.finish(error));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/near.zip",
                        std::string(sink.bytes.begin(), sink.bytes.end())));
  harness::runPython(
      "import struct, zipfile\n"
      "z = zipfile.ZipFile('near.zip')\n"
      "assert z.read('near') == b'\\0' * 4500\n"
      "e = z.infolist()[0]\n"
      "assert e.extract_version == 45, e.extract_version\n"
      "assert struct.unpack_from('<H', open('near.zip', 'rb').read(), 4)[0] "
      "== 45\n"
      "assert e.file_size == 4500 and e.extra[:2] == b'UX'\n");
}
