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

#include "lsbom/lsbom.h"

#include <cstdlib>
#include <ctime>
#include <sstream>
#include <string>
#include <vector>

#include "common/formats/archive/bom.h"
#include "common/tests/harness/bom-fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

struct Result {
  int status;
  std::string out, err;
};

Result run(const std::vector<std::string> &args) {
  std::ostringstream out, err;
  const int status = lsbom::run(args, out, err);
  return {status, out.str(), err.str()};
}

std::string write(const std::string &name, const util::Bytes &content) {
  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path,
                        std::string(content.begin(), content.end())));
  return path;
}

archive::BomEntry entry(size_t parent, const std::string &name,
                        archive::BomType type, uint32_t mode, uint64_t size,
                        uint32_t checksum) {
  archive::BomEntry result;
  result.parent = parent;
  result.name = name;
  result.type = type;
  result.mode = mode;
  result.uid = 501;
  result.gid = 20;
  result.mtime = 981169506;
  result.size = size;
  result.checksum = checksum;
  return result;
}

// A directory, a universal program and a link to "dir/sub".
std::string makePackageBom() {
  std::vector<archive::BomEntry> entries = {
      entry(archive::NoBomEntry, ".", archive::BOM_DIRECTORY, 040755, 0, 0),
      entry(0, "dir", archive::BOM_DIRECTORY, 040755, 0, 0),
      entry(0, "link", archive::BOM_SYMLINK, 0120755, 7, 0),
      entry(0, "program", archive::BOM_FILE, 0100755, 100000, 42)};
  entries[2].target = "dir/sub";
  entries[3].universal = true;
  entries[3].archs = {{0x01000007, 3, 1000, 7}, {0x0100000c, 0, 2000, 8}};
  util::Bytes bom;
  std::string error;
  REQUIRE(archive::writeBom(entries, archive::sumBomTotals(entries), bom,
                            error));
  return write("package.bom", bom);
}

// The expected lines are those of lsbom of macOS 27.
const char *const Default = ".\t40755\t501/20\n"
                            "./dir\t40755\t501/20\n"
                            "./link\t120755\t501/20\t7\t2962596577\tdir/sub\n"
                            "./program\t100755\t501/20\t100000\t42\n";

} // unnamed namespace

TEST("lsbom lists modes, owners, sizes and checksums") {
  const Result result = run({makePackageBom()});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, Default);
  CHECK_EQ(result.err, "");
}

TEST("lsbom selects types, paths, modes and architectures") {
  const std::string bom = makePackageBom();
  CHECK_EQ(run({"-s", bom}).out, ".\n./dir\n./link\n./program\n");
  CHECK_EQ(run({bom, "-sfl"}).out, "./link\n./program\n");
  CHECK_EQ(run({"-d", "-x", bom}).out, ".\t501/20\n./dir\t501/20\n");
  CHECK_EQ(run({"--arch", "arm64e", "-f", bom}).out,
           "./program\t100755\t501/20\t2000\t8\n");
  CHECK_EQ(run({"--arch=ppc", "-s", "-f", bom}).out, "");
}

TEST("lsbom -m and -p print times in the local time") {
  setenv("TZ", "UTC", 1);
  tzset();
  const std::string bom = makePackageBom();
  CHECK_EQ(run({"-m", "-f", bom}).out,
           "./program\t100755\t501/20\t100000\t42\t"
           "Sat Feb  3 03:05:06 2001\n");
  CHECK_EQ(run({"-f", "-p", "FMTt", bom}).out,
           "\"./program\"\t-rwxr-xr-x \tSat Feb  3 03:05:06 2001\t"
           "981169506\n");
  // A directory has empty fields, and no separator before an empty "S".
  CHECK_EQ(run({"-d", "-p", "sfSc", bom}).out, "\t.\t\n\t./dir\t\n");
  CHECK_EQ(run({"-f", "-pS/?", bom}).out,
           "100,000\t501/20\t<unknown>/staff\n");
}

TEST("lsbom prints the number of a device and selects it") {
  util::Bytes number;
  util::appendBE32(number, 16777220);
  const std::string bom = write(
      "device.bom",
      harness::makeBomFile(
          {{0, 1, ".", harness::makeBomRecord(2, 040755, 0, 0, 1, 64,
                                              util::Bytes())},
           {1, 2, "disk",
            harness::makeBomRecord(4, 060640, 0, 5, 1, 0, number)}}));
  CHECK_EQ(run({"-b", bom}).out, "./disk\t60640\t0/5\t16777220\n");
  CHECK_EQ(run({"-c", bom}).out, "");
  CHECK_EQ(run({"-b", "-pGsc", bom}).out, "operator\t0\t\n");
}

TEST("lsbom ends with 1 for a file that it cannot read") {
  const std::string bom = makePackageBom();
  const std::string junk = write("junk", util::Bytes(100, 'x'));
  const Result result = run({junk, ut::tmpDir() + "/none", bom});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, Default);
  CHECK_CONTAINS(result.err, "lsbom: " + junk + ": not a BOMStore file\n");
  CHECK_CONTAINS(result.err, "lsbom: can't open ");
}

TEST("lsbom refuses unknown options and letters") {
  for (const std::vector<std::string> &args :
       std::vector<std::vector<std::string>>{{},
                                             {"-z", "x"},
                                             {"-p", "z", "x"},
                                             {"-p", "fF", "x"},
                                             {"--arch", "none", "x"},
                                             {"-p"}}) {
    const Result result = run(args);
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.out, "");
    CHECK_CONTAINS(result.err, "Usage: lsbom");
  }
}
