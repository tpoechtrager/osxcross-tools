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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/


#include <cstdio>
#include <cstring>

#include "common/base/platform/attributes.h"
#include "common/formats/archive/cpio-writer.h"
#include "common/formats/compress/output-sink.h"
#include "common/tests/harness/xar-fixtures.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::vector<uint8_t> toBytes(const std::string &text) {
  return std::vector<uint8_t>(text.begin(), text.end());
}

void set(const std::string &path, const std::string &name,
         const std::string &value) {
  if (!platform::writeEntryAttribute(path, name, toBytes(value)))
    SKIP("no extended attributes here");
}

std::string get(const std::string &path, const std::string &name) {
  std::vector<uint8_t> data;

  if (!platform::readEntryAttribute(path, name, data))
    return "(none)";

  return std::string(data.begin(), data.end());
}

// A cpio archive of files with these names and contents.
std::string
makeCpio(const std::vector<std::pair<std::string, std::string> > &files) {
  compress::MemorySink out;
  archive::CpioWriter writer(out);
  std::string error;
  uint64_t inode = 0;

  for (const std::pair<std::string, std::string> &file : files) {
    archive::CpioEntry entry;
    entry.name = file.first;
    entry.mode = 0100444;
    entry.nlink = 1;
    entry.ino = inode++;
    entry.size = file.second.size();
    REQUIRE(writer.addEntry(entry, error));
    REQUIRE(writer.writeData(
        reinterpret_cast<const uint8_t *>(file.second.data()),
        file.second.size(), error));
  }

  REQUIRE(writer.finish(error));
  return std::string(out.bytes.begin(), out.bytes.end());
}

void append32(std::string &out, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8)
    out += static_cast<char>(value >> shift & 0xff);
}

// An AppleDouble file with a resource fork alone.
std::string makeAppleDouble(const std::string &fork) {
  std::string out;
  append32(out, 0x00051607);
  append32(out, 0x00020000);
  out += std::string(16, ' ');
  out += std::string("\0\1", 2);
  append32(out, 2);
  append32(out, 38);
  append32(out, static_cast<uint32_t>(fork.size()));
  return out + fork;
}

std::string writePackage(const std::string &name, const std::string &table,
                         const std::string &heap) {
  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path, harness::makeXar(table, heap)));
  return path;
}

std::string ea(const std::string &name, size_t offset,
               const std::string &value) {
  return "<ea id=\"0\"><name>" + name + "</name><length>" +
         std::to_string(value.size()) + "</length><offset>" +
         std::to_string(offset) + "</offset><size>" +
         std::to_string(value.size()) +
         "</size><encoding style=\"application/octet-stream\"/></ea>";
}

} // unnamed namespace

TEST("--flatten stores extended attributes and --expand restores them") {
  const std::string dir = ut::tmpDir() + "/xattr";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir + "/Scripts"));
  REQUIRE(ut::writeFile(dir + "/a", "hello"));
  REQUIRE(ut::writeFile(dir + "/empty", ""));
  REQUIRE(ut::writeFile(dir + "/Scripts/s", "s"));
  set(dir + "/a", "com.example.a", "valA");
  set(dir + "/a", "com.apple.ResourceFork", "RSRC");
  set(dir + "/empty", "com.example.e", "valE");
  set(dir + "/Scripts/s", "com.example.s", "valS");

  const std::string package = ut::tmpDir() + "/xattr.pkg";
  harness::Result result = harness::runTool({"--flatten", dir, package});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  const std::string out = ut::tmpDir() + "/xattr.out";
  ut::removeAll(out);
  result = harness::runTool({"--expand", package, out});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(get(out + "/a", "com.example.a"), "valA");
  CHECK_EQ(get(out + "/a", "com.apple.ResourceFork"), "RSRC");
  CHECK_EQ(get(out + "/empty", "com.example.e"), "valE");
  // As Apple's pkgutil: none inside of a Scripts archive.
  CHECK_EQ(get(out + "/Scripts/s", "com.example.s"), "(none)");
}

TEST("--expand-full merges the ._ files of a payload, --expand keeps those "
     "of Scripts") {
  const std::string probe = ut::tmpDir() + "/probe";
  REQUIRE(ut::writeFile(probe, ""));
  set(probe, "com.example.p", "p");

  const std::string cpio = makeCpio({{"./._r", makeAppleDouble("RSRC")},
                                     {"./r", "data"},
                                     {"./._alone", makeAppleDouble("x")},
                                     {"./._text", "not AppleDouble"},
                                     {"./text", "t"}});
  const std::string package = writePackage(
      "double.pkg",
      harness::makeFileElement("1", "Payload", 0, cpio) +
          harness::makeFileElement("2", "Scripts", 0, cpio),
      cpio);
  const std::string out = ut::tmpDir() + "/double.out";
  ut::removeAll(out);
  harness::Result result =
      harness::runTool({"--expand-full", package, out});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");

  for (const char *part : {"/Payload", "/Scripts"}) {
    const std::string dir = out + part;
    CHECK_EQ(get(dir + "/r", "com.apple.ResourceFork"), "RSRC");
    CHECK(!ut::pathExists(dir + "/._r"));
    CHECK(ut::pathExists(dir + "/._alone"));
    CHECK(ut::pathExists(dir + "/._text"));
  }

  ut::removeAll(out);
  result = harness::runTool({"--expand", package, out});
  CHECK_EQ(result.status, 0);
  CHECK(ut::pathExists(out + "/Scripts/._r"));
  CHECK_EQ(get(out + "/Scripts/r", "com.apple.ResourceFork"), "(none)");
}

TEST("one warning for the attributes that cannot be restored") {
  // Longer than any system takes.
  const std::string name(300, 'n');
  const std::string table =
      "<file id=\"1\"><name>a</name><type>file</type>" + ea(name, 0, "v") +
      "</file><file id=\"2\"><name>b</name><type>file</type>" +
      ea(name, 0, "v") + "</file>";
  const std::string package = writePackage("long.pkg", table, "v");
  const std::string out = ut::tmpDir() + "/long.out";
  ut::removeAll(out);
  const harness::Result result =
      harness::runTool({"--expand", package, out});
  CHECK_EQ(result.status, 0);
  CHECK(ut::pathExists(out + "/b"));
  const std::string start = "pkgutil: warning: not all extended attributes "
                            "could be restored, such as '";
  CHECK_EQ(result.err.substr(0, start.size()), start);
  CHECK_EQ(result.err.find('\n'), result.err.size() - 1);
}
