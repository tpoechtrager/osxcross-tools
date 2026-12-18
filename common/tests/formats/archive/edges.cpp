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
#include <cstring>

#include "common/formats/archive/cpio.h"
#include "common/formats/archive/tar.h"
#include "common/formats/archive/xml.h"
#include "common/formats/compress/sink.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

// What happens at the exact limit of a check: the last value that is allowed
// and the first that is not. The readers of the fixtures say whether an input
// is refused; here the reason is looked at as well, because a check that is
// one off could still be caught by the next one with another message.

namespace {

class MemorySink : public compress::Sink {
public:
  bool write(const uint8_t *data, size_t size) override {
    bytes.insert(bytes.end(), data, data + size);
    return true;
  }

  std::vector<uint8_t> bytes;
};

class Ignore : public archive::CpioHandler {
public:
  Action entry(const archive::CpioEntry &) override { return SKIP_DATA; }
};

std::string failureOf(const harness::Case &entry) {
  Ignore handler;
  archive::CpioReader reader(handler);
  std::string error;

  if (reader.feed(entry.input.data(), entry.input.size(), error) &&
      reader.finished())
    return "";

  return error;
}

} // unnamed namespace

TEST("tar: 8 GiB less one byte is an octal size, 8 GiB is a pax size") {
  struct Row {
    uint64_t size;
    bool pax;
  };
  const Row rows[] = {{077777777777ull, false}, {077777777777ull + 1, true}};

  for (const Row &row : rows) {
    ut::Context context(std::to_string(row.size));
    MemorySink sink;
    archive::TarWriter writer(sink);
    archive::TarEntry entry;
    entry.path = "big";
    entry.size = row.size;
    std::string error;
    REQUIRE(writer.begin(entry, error));
    // The header is the last block of what was written.
    REQUIRE(sink.bytes.size() >= 512);
    const uint8_t *header = sink.bytes.data() + sink.bytes.size() - 512;
    std::string sizeField(reinterpret_cast<const char *>(header + 124), 11);
    const std::string all(sink.bytes.begin(), sink.bytes.end());
    CHECK_EQ(all.find("size=") != std::string::npos, row.pax);

    // With a pax record the size of the header is not the real one.
    CHECK_EQ(sizeField == "77777777777", !row.pax);
  }
}

TEST("tar: a time of 8 GiB seconds less one is octal, one more is pax") {
  const int64_t times[] = {077777777777ll, 077777777777ll + 1, -1};

  for (int64_t time : times) {
    ut::Context context(std::to_string(time));
    MemorySink sink;
    archive::TarWriter writer(sink);
    archive::TarEntry entry;
    entry.path = "f";
    entry.mtime = time;
    std::string error;
    REQUIRE(writer.begin(entry, error));
    REQUIRE(writer.end(error));
    const std::string all(sink.bytes.begin(), sink.bytes.end());
    CHECK_EQ(all.find("mtime=") != std::string::npos, time != 077777777777ll);
  }
}

TEST("cpio: the reasons for a name that is not allowed") {
  for (const harness::Case &entry : harness::loadCases("cpio")) {
    if (entry.name == "invalid-name-size-zero" ||
        entry.name == "invalid-name-size-huge") {
      ut::Context context(entry.name);
      CHECK_CONTAINS(failureOf(entry), "length of a cpio name");
    } else if (entry.name == "invalid-name-without-nul" ||
               entry.name == "invalid-name-with-nul-inside") {
      ut::Context context(entry.name);
      CHECK_CONTAINS(failureOf(entry), "invalid cpio name");
    } else if (entry.name == "invalid-bad-magic") {
      CHECK_CONTAINS(failureOf(entry), "not a cpio header");
    }
  }
}

TEST("xml: the character references at the edges of the allowed ranges") {
  struct Row {
    const char *reference;
    bool ok;
  };
  const Row rows[] = {{"&#x10FFFF;", true}, {"&#x110000;", false},
                      {"&#xD7FF;", true},   {"&#xD800;", false},
                      {"&#xDFFF;", false},  {"&#xE000;", true},
                      {"&#xFFFD;", true},   {"&#xFFFE;", false},
                      {"&#xFFFF;", false},  {"&#x0;", false},
                      {"&#1;", true},       {"&#x;", false},
                      {"&#xG;", false},     {"&#12a;", false},
                      {"&#x7f;", true},     {"&#x80;", true},
                      {"&#x7ff;", true},    {"&#x800;", true},
                      {"&#xffff;", false},  {"&#x10000;", true}};

  for (const Row &row : rows) {
    ut::Context context(row.reference);
    const std::string text = std::string("<a>") + row.reference + "</a>";
    archive::XmlNode root;
    std::string error;
    CHECK_EQ(archive::parseXml(reinterpret_cast<const uint8_t *>(text.data()),
                               text.size(), root, error),
             row.ok);

    if (!row.ok)
      CHECK_CONTAINS(error, "character reference");
  }

  // The length of the UTF-8 of each.
  const struct {
    const char *reference;
    size_t length;
  } lengths[] = {{"&#x7f;", 1},  {"&#x80;", 2},   {"&#x7ff;", 2},
                 {"&#x800;", 3}, {"&#xffd;", 3},  {"&#xd7ff;", 3},
                 {"&#xe000;", 3}, {"&#x10000;", 4}, {"&#x10ffff;", 4}};

  for (const auto &row : lengths) {
    ut::Context context(row.reference);
    const std::string text = std::string("<a>") + row.reference + "</a>";
    archive::XmlNode root;
    std::string error;
    REQUIRE(archive::parseXml(reinterpret_cast<const uint8_t *>(text.data()),
                              text.size(), root, error));
    CHECK_EQ(root.text.size(), row.length);
  }
}
