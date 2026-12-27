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
