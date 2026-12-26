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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

// The decoder of tests/scripts/aws_chunked.py, which the test server uses for
// the uploads of other clients.

#include <string>

#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

// "Hello, World" in two chunks; the CRC32 is that of zlib.
const char *const Chunks = "7\r\nHello, \r\n5\r\nWorld\r\n0\r\n";

ut::RunResult decode(const std::string &body, int length) {
  const std::string path = ut::tmpDir() + "/body";
  REQUIRE(ut::writeFile(path, body));
  return ut::runProcess(
      {harness::requirePython(), "-I",
       std::string(UT_SOURCE_DIR) + "/tests/scripts/aws_chunked.py", path,
       std::to_string(length)},
      {"PATH=/usr/bin:/bin"}, std::string(), ut::tmpDir(),
      ut::DefaultTimeoutSeconds);
}

std::string makeBody(const char *checksum) {
  return Chunks + std::string("x-amz-checksum-crc32:") + checksum +
         "\r\n\r\n";
}

} // unnamed namespace

TEST("the decoder of aws-chunked checks the data") {
  ut::RunResult result = decode(makeBody("JluGxg=="), 12);
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, "Hello, World");

  result = decode(makeBody("AAAAAA=="), 12);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "wrong CRC32\n");

  result = decode(makeBody("JluGxg=="), 13);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "12 bytes instead of 13\n");

  result = decode(makeBody("JluGxg=="), 11);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "more data than announced\n");

  result = decode(Chunks, 12);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "a line without an end\n");
}
