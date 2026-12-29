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

#include "common/base/macho/file.h"
#include "common/base/macho/macho.h"
#include "common/formats/archive/bom.h"
#include "harness/archives.h"
#include "harness/run.h"
#include "test-framework/test.h"

using harness::Sandbox;

namespace {

// The header of a thin Mach-O file without load commands.
util::Bytes thinFile(uint32_t cpuType, uint32_t cpuSubtype) {
  util::Bytes bytes(32);
  const uint32_t words[] = {macho::Magic64, cpuType, cpuSubtype, 2, 0, 0, 0};

  for (size_t i = 0; i < 7; i++)
    macho::write32(bytes.data() + 4 * i, words[i], false);

  return bytes;
}

std::string text(const util::Bytes &bytes) {
  return std::string(bytes.begin(), bytes.end());
}

const uint32_t ARM64 = macho::CPUTypeARM64, X86 = macho::CPUTypeX8664;

// A universal file of x86_64, arm64 and arm64e.
std::string universalFile(util::Bytes *out = nullptr) {
  macho::Container container;
  container.fat = true;
  std::vector<util::Bytes> slices;
  const uint32_t cpus[][2] = {{X86, 3}, {ARM64, 0}, {ARM64, 2}};

  for (const auto &cpu : cpus) {
    macho::Slice slice;
    slice.cpuType = cpu[0];
    slice.cpuSubtype = cpu[1];
    container.slices.push_back(slice);
    slices.push_back(thinFile(cpu[0], cpu[1]));
  }

  const util::Bytes bytes = macho::assemble(container, slices);

  if (out)
    *out = slices[1];

  return text(bytes);
}

std::vector<std::string> slicesOf(const std::string &content) {
  const util::Bytes bytes(content.begin(), content.end());
  macho::Container container;
  std::string error;
  REQUIRE(macho::parseContainer(bytes, container, error));
  std::vector<std::string> names;

  for (const macho::Slice &slice : container.slices)
    names.push_back(macho::getArchName(slice.cpuType, slice.cpuSubtype));

  return names;
}

} // unnamed namespace

TEST("--arch thins universal files and leaves out other architectures") {
  Sandbox sandbox;
  util::Bytes arm64;
  const std::string universal = universalFile(&arm64);
  harness::write("src/fat", universal);
  harness::write("src/intel", text(thinFile(X86, 3)));
  harness::write("src/arm", text(arm64));
  harness::write("src/text", "text");
  harness::setTime("src/fat", 1000000000, 0);
  harness::setTime("src/arm", 1000000000, 0);

  const harness::Result result =
      harness::run({"--arch", "arm64", "src", "out"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "ditto: ./src/./intel: left out, it has none of the "
                       "wanted architectures\n");
  CHECK_EQ(harness::tree("out"), "arm fat text");
  CHECK(harness::read("out/fat") == text(arm64));
  CHECK(harness::timeOf("out/fat") != "1000000000.0");
  CHECK_EQ(harness::timeOf("out/arm"), "1000000000.0");

  harness::succeed({"--arch=x86_64", "--arch=arm64e", "src/fat", "two"});
  CHECK(slicesOf(harness::read("two")) ==
        (std::vector<std::string>{"x86_64", "arm64e"}));
  harness::succeed({"--arch=x86_64", "--arch=arm64e", "--arch=arm64",
                    "src/fat", "all"});
  CHECK(harness::read("all") == universal);

  harness::succeed({"-ck", "--arch", "arm64", "src/fat", "o.zip"});
  CHECK(harness::zipData("o.zip", "fat") == text(arm64));

  harness::fail({"--arch", "frob", "src", "no"},
                "ditto: can't get arch info for 'frob'\n"
                "ditto: Could not parse the Mach-O architectures to copy\n");
  CHECK(!harness::exists("no"));
}

TEST("--bom copies what the bill of materials lists") {
  Sandbox sandbox;
  harness::write("src/a", "a");
  harness::write("src/b", "b");
  harness::write("src/sub/c", "c");
  harness::write("src/sub/d", "d");
  harness::write("src/other/e", "e");

  std::vector<archive::BomEntry> entries(4);
  entries[0].name = ".";
  entries[0].type = archive::BOM_DIRECTORY;
  entries[0].mode = 040755;
  entries[1] = entries[0];
  entries[1].parent = 0;
  entries[1].name = "sub";
  entries[2].parent = 0;
  entries[2].name = "a";
  entries[2].mode = 0100644;
  entries[3] = entries[2];
  entries[3].parent = 1;
  entries[3].name = "c";
  std::vector<uint8_t> bom;
  std::string error;
  REQUIRE(archive::writeBom(entries, archive::sumBomTotals(entries), bom,
                            error));
  harness::write("list.bom", text(bom));

  harness::succeed({"--bom", "list.bom", "src", "out"});
  CHECK_EQ(harness::tree("out"), "a sub/ sub/c");
  harness::succeed({"-c", "--bom", "list.bom", "src", "o.cpio"});
  CHECK_EQ(harness::cpioNames(harness::read("o.cpio")),
           ". ./a ./sub ./sub/c");

  harness::fail({"--bom", "nope.bom", "src", "no"},
                "ditto: ERROR: Can't access nope.bom: No such file or "
                "directory\n");
  harness::write("bad.bom", "junk");
  const harness::Result result =
      harness::run({"--bom", "bad.bom", "src", "no"});
  CHECK_EQ(result.status, 1);
  CHECK(result.err.find("ditto: ERROR: Can't open bom bad.bom: ") == 0);
  CHECK(!harness::exists("no"));
}

TEST("--bom goes by the name of a source that is a file") {
  Sandbox sandbox;
  harness::write("src/a", "a");
  harness::write("src/b", "b");
  harness::makeLink("a", "src/la");
  harness::makeLink("b", "src/lb");

  std::vector<archive::BomEntry> entries(2);
  entries[0].name = ".";
  entries[0].type = archive::BOM_DIRECTORY;
  entries[0].mode = 040755;
  entries[1].parent = 0;
  entries[1].name = "a";
  entries[1].mode = 0100644;
  std::vector<uint8_t> bom;
  std::string error;
  REQUIRE(archive::writeBom(entries, archive::sumBomTotals(entries), bom,
                            error));
  harness::write("list.bom", text(bom));

  harness::succeed({"--bom", "list.bom", "src/a", "out"});
  CHECK_EQ(harness::read("out"), "a");
  harness::succeed({"--bom", "list.bom", "src/la", "linked"});
  CHECK_EQ(harness::read("linked"), "a");
  harness::succeed({"-ck", "--bom", "list.bom", "src/a", "o.zip"});
  CHECK_EQ(harness::zipNames("o.zip"), "a");

  // As Apple's tool: the run fails without a message.
  harness::fail({"--bom", "list.bom", "src/b", "a"}, "");
  harness::fail({"--bom", "list.bom", "src/lb", "no"}, "");
  harness::fail({"-ck", "--bom", "list.bom", "src/b", "no.zip"}, "");
  CHECK(!harness::exists("a"));
  CHECK(!harness::exists("no"));
  CHECK(!harness::exists("no.zip"));
}
