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

#include "common/codesign/requirements/requirements.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Reads the escapes of csreq-corpus.txt: \n, \t, \r, \\ and \xHH.
bool unescape(const std::string &text, std::string &out) {
  out.clear();

  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '\\') {
      out += text[i];
      continue;
    }

    if (++i >= text.size())
      return false;

    switch (text[i]) {
    case 'n':
      out += '\n';
      break;
    case 't':
      out += '\t';
      break;
    case 'r':
      out += '\r';
      break;
    case '\\':
      out += '\\';
      break;
    case 'x': {
      util::Bytes byte;

      if (i + 2 >= text.size() || !util::fromHex(text.substr(i + 1, 2), byte))
        return false;

      out += static_cast<char>(byte[0]);
      i += 2;
      break;
    }
    default:
      return false;
    }
  }

  return true;
}

} // unnamed namespace

// csreq-corpus.txt lists texts with the result of Apple's csreq on macOS 26:
// the compiled bytes and the text of csreq -t, or a rejection. The texts are
// ours (made by a generator that covers the grammar and mutates its output),
// not Apple's. The compiler must give the same bytes and the decompiler the
// same text.
TEST("the compiler and decompiler agree with csreq") {
  const std::string path =
      ut::sourceDir() + "/tests/codesign/requirements/csreq-corpus.txt";
  std::string file;
  REQUIRE(ut::readFile(path, file));

  std::string input, text;
  util::Bytes expected;
  bool reject = false;
  int records = 0;
  int lineNumber = 0;

  const auto check = [&]() {
    if (records == 0)
      return;

    ut::Context context("csreq-corpus.txt record " + std::to_string(records) +
                        ": " + input);
    util::Bytes blob;
    std::string error, decompiled;

    if (reject) {
      CHECK(!requirements::compile(input, blob, error));
      return;
    }

    REQUIRE(requirements::compile(input, blob, error));
    CHECK_EQ(util::toHex(blob), util::toHex(expected));
    REQUIRE(requirements::decompile(blob, decompiled, error));
    CHECK_EQ(decompiled, text);
  };

  for (const std::string &line : ut::splitLines(file)) {
    ++lineNumber;

    if (line.compare(0, 3, "in ") == 0) {
      check();
      ++records;
      reject = false;
      REQUIRE(unescape(line.substr(3), input));
    } else if (line == "reject") {
      reject = true;
    } else if (line.compare(0, 4, "bin ") == 0) {
      REQUIRE(util::fromHex(line.substr(4), expected));
    } else if (line.compare(0, 5, "text ") == 0) {
      REQUIRE(unescape(line.substr(5), text));
    } else if (!line.empty() && line[0] != '#') {
      FAIL("csreq-corpus.txt:" + std::to_string(lineNumber) +
           ": unknown line");
    }
  }

  check();
  CHECK(records > 400);
}
