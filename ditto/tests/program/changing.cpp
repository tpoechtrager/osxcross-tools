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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

// Source files that another process writes while they are read. The change is
// made by the reading itself, so that no test depends on timing.

#include <cstdio>
#include <set>
#include <sstream>
#include <unistd.h>

#include "archive/archive-output.h"
#include "common/formats/compress/output-sink.h"
#include "copy/directory-output.h"
#include "copy/file-source.h"
#include "harness/archives.h"
#include "harness/run.h"
#include "test-framework/test.h"

using harness::Sandbox;

namespace {

void append(const std::string &path, const std::string &text) {
  std::FILE *file = std::fopen(path.c_str(), "ab");
  REQUIRE(file != nullptr);
  REQUIRE(std::fwrite(text.data(), 1, text.size(), file) == text.size());
  REQUIRE(std::fclose(file) == 0);
}

// Changes the file before a read, once or before every one.
class Changing : public archive::Source {
public:
  Changing(const archive::Source &data, std::function<void()> change,
           bool always = false)
      : data(data), change(change), always(always), reads(0) {}

  uint64_t size() const override { return data.size(); }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    if (always || reads == 0)
      change();

    reads++;
    return data.read(offset, buffer, size, error);
  }

private:
  const archive::Source &data;
  const std::function<void()> change;
  const bool always;
  mutable unsigned reads;
};

// Hands the file "f" to an output as the walker does, changed while it is
// read. Returns what was said.
std::string feed(copy::Output &output, std::ostringstream &messages,
                 std::function<void()> change, bool always = false) {
  platform::FileReader reader;
  REQUIRE(reader.open("f"));
  copy::Item item;
  REQUIRE(platform::getTreeEntry("f", false, item.info));
  item.name = item.relative = "f";
  item.display = "./f";
  const copy::FileSource file(reader, output.follows());
  const Changing data(file, change, always);
  output.file(item, data, copy::Attributes());
  return messages.str();
}

std::string copyChanging(std::function<void()> change, bool always = false) {
  std::ostringstream messages;
  program::Console console(messages, 0);
  platform::Directory base;
  harness::makeDirectory("out");
  REQUIRE(base.openRoot("out"));
  const std::set<copy::Identity> sources;
  copy::DirectoryOutput output(console, base, "out", false, sources);
  return feed(output, messages, change, always);
}

} // unnamed namespace

TEST("a copy gets what a file grew by while it was read") {
  Sandbox sandbox;
  harness::write("f", "abc");
  CHECK_EQ(copyChanging([] { append("f", "def"); }), "");
  CHECK_EQ(harness::read("out/f"), "abcdef");

  harness::write("f", "");
  CHECK_EQ(copyChanging([] { append("f", "new"); }), "");
  CHECK_EQ(harness::read("out/f"), "new");

  // One that keeps growing is followed a few times only.
  harness::write("f", "abc");
  CHECK_EQ(copyChanging([] { append("f", "+"); }, true), "");
  const size_t size = harness::read("out/f").size();
  CHECK_EQ(size, 3u + copy::FileSource::MaxRounds);
}

TEST("a copy of a file that shrank while it was read fails") {
  Sandbox sandbox;
  harness::write("f", "abcdef");
  const std::string said =
      copyChanging([] { REQUIRE(truncate("f", 2) == 0); });
  CHECK_CONTAINS(said, "the file changed while it was read");
  CHECK(!harness::exists("out/f"));
}

TEST("an archive of a file that changed while it was read fails") {
  Sandbox sandbox;

  for (const char *content : {"abc", ""}) {
    for (bool zip : {false, true}) {
      ut::Context context(std::string(zip ? "ZIP " : "CPIO ") + content);
      harness::write("f", content);
      std::ostringstream messages;
      program::Console console(messages, 0);
      compress::MemorySink sink;
      std::unique_ptr<archive::ArchiveOutput> output;
      archive::ZipOptions options;
      options.dittoStyle = true;

      if (zip)
        output.reset(
            new archive::ZipOutput(console, "", false, sink, options));
      else
        output.reset(new archive::CpioOutput(console, "", sink));

      const std::string said =
          feed(*output, messages, [] { append("f", "def"); });
      CHECK_CONTAINS(said, "./f: the file changed while it was read");
      CHECK(console.failed);
    }
  }
}
