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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

// The images are decoded and checked by the Python scripts of
// common/tests/scripts, which share nothing with the writers. The messages are
// those of Apple's hdiutil on macOS 27 where it has them.

#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>

#include "common/base/platform/attributes.h"
#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/image/udif.h"
#include "common/tests/harness/image.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using harness::Volume;

namespace {

const long Time = 1000000000;

void setTime(const std::string &path, long seconds) {
  struct timeval times[2];
  times[0].tv_sec = times[1].tv_sec = seconds;
  times[0].tv_usec = times[1].tv_usec = 0;
  REQUIRE(utimes(path.c_str(), times) == 0);
}

void write(const std::string &path, const std::string &content,
           unsigned mode = 0644) {
  REQUIRE(ut::writeFile(path, content));
  REQUIRE(chmod(path.c_str(), mode) == 0);
}

bool exists(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, false, info);
}

void makeFolder(const std::string &path, unsigned mode = 0755) {
  REQUIRE(ut::makeDirs(path));
  REQUIRE(chmod(path.c_str(), mode) == 0);
}

// A folder "src" to make images of, in the current directory.
struct Setup {
  Setup() : dir(ut::tmpDir() + "/create"), src(dir + "/src") {
    ut::removeAll(dir);
    makeFolder(src, 0750);
    write(src + "/hello.txt", "hello\n", 0640);
    makeFolder(src + "/sub", 0700);
    write(src + "/sub/empty", "");
    write(src + "/sub/.hidden", "x", 04755);
    REQUIRE(ut::makeSymlink("../hello.txt", src + "/sub/link"));
    write(src + "/.DS_Store", "ds");
    setTime(src + "/hello.txt", Time);
    REQUIRE(chdir(dir.c_str()) == 0);
  }

  std::string dir, src;
};

// "mode=... uid=... gid=..." of a file or folder, as hfs-check.py prints it.
// On the BSDs and macOS a new file has the group of its folder, not that of
// the process.
std::string meta(unsigned mode) {
  char text[16];
  snprintf(text, sizeof(text), "%o", mode);
  struct stat st;
  REQUIRE(stat(ut::tmpDir().c_str(), &st) == 0);
  return "mode=" + std::string(text) + " uid=" + std::to_string(getuid()) +
         " gid=" + std::to_string(st.st_gid);
}

// The data of the file 'path' in a listing, in hexadecimal.
std::string dataOf(const std::string &listing, const std::string &path) {
  const size_t line = listing.find("\nF " + path + " mode=");
  REQUIRE(line != std::string::npos);
  const size_t end = listing.find('\n', line + 1);
  const size_t at = listing.find(" data=", line);
  REQUIRE(at < end);
  return listing.substr(at + 6, listing.find_first_of(" \n", at + 6) - at - 6);
}

harness::Result run(std::vector<std::string> args) {
  args.insert(args.begin(), "create");
  return harness::runTool(args);
}

void create(const std::vector<std::string> &args) {
  const harness::Result result = run(args);
  REQUIRE(result.status == 0);
  CHECK_EQ(result.err, "");
}

std::string failure(const std::vector<std::string> &args) {
  const harness::Result result = run(args);
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "");
  return result.err;
}

std::string failed(const std::string &reason) {
  return "hdiutil: create failed - " + reason + "\n";
}

} // unnamed namespace

TEST("create puts the contents of a folder into a volume with its name") {
  const Setup setup;
  const harness::Result result = run({"-srcfolder", "src", "out"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "created: " + setup.dir + "/out.dmg\n");
  const std::string listing = harness::listImage("out.dmg");
  CHECK_CONTAINS(listing, "variant=1\n");
  CHECK_CONTAINS(listing, "types=zlib name=disk image (Apple_HFS : 4)\n");
  CHECK_CONTAINS(listing, "volume src ");
  CHECK_CONTAINS(listing, "files=5 folders=1\n");
  CHECK_CONTAINS(listing, "D . " + meta(040750));
  CHECK_CONTAINS(listing, "F hello.txt " + meta(0100640) +
                              " mtime=1000000000 size=6 data=68656c6c6f0a\n");
  CHECK_CONTAINS(listing, "D sub " + meta(040700));
  CHECK_CONTAINS(listing, "F sub/.hidden " + meta(0104755));
  CHECK_CONTAINS(listing, "size=0 data=\n");
  CHECK_CONTAINS(listing, "L sub/link " + meta(0120755));
  CHECK_CONTAINS(listing, "target=../hello.txt\n");
  CHECK_CONTAINS(listing, "F .DS_Store ");
}

TEST("create puts a bundle into the volume as a folder") {
  const Setup setup;
  makeFolder("Tool.app/Contents", 0750);
  write("Tool.app/Contents/x", "x");
  create({"-quiet", "-srcfolder", "Tool.app/", "out"});
  const std::string listing = harness::listImage("out.dmg");
  CHECK_CONTAINS(listing, "volume Tool ");
  CHECK_CONTAINS(listing, "D Tool.app ");
  CHECK_EQ(dataOf(listing, "Tool.app/Contents/x"), "78");
}

TEST("create follows a source that is a link") {
  const Setup setup;
  REQUIRE(ut::makeSymlink("src", "folder link"));
  create({"-quiet", "-srcfolder", "folder link", "folder"});
  std::string listing = harness::listImage("folder.dmg");
  CHECK_CONTAINS(listing, "volume folder link ");
  CHECK_EQ(dataOf(listing, "hello.txt"), "68656c6c6f0a");

  REQUIRE(ut::makeSymlink("src/hello.txt", "file link"));
  create({"-quiet", "-srcfolder", "file link", "file"});
  listing = harness::listImage("file.dmg");
  CHECK_CONTAINS(listing, "volume file link ");
  CHECK_CONTAINS(listing, "files=1 folders=0\n");
  // The file has the name of the target, the root the mode of a file with
  // search permissions.
  CHECK_CONTAINS(listing, "D . " + meta(040750));
  CHECK_CONTAINS(listing, "F hello.txt " + meta(0100640));
  CHECK_EQ(dataOf(listing, "hello.txt"), "68656c6c6f0a");
}

TEST("create puts several sources into a volume named untitled") {
  const Setup setup;
  write("first", "1", 0600);
  create({"-quiet", "-srcfolder", "first", "-srcdir", "src", "out"});
  const std::string listing = harness::listImage("out.dmg");
  CHECK_CONTAINS(listing, "volume untitled ");
  CHECK_CONTAINS(listing, "D . " + meta(040700));
  CHECK_CONTAINS(listing, "F first " + meta(0100600));
  CHECK_CONTAINS(listing, "D src " + meta(040750));
  CHECK_EQ(dataOf(listing, "first"), "31");
  CHECK_EQ(dataOf(listing, "src/hello.txt"), "68656c6c6f0a");
  CHECK_EQ(dataOf(listing, "src/sub/.hidden"), "78");
}

TEST("create takes the name and the root metadata of the volume") {
  const Setup setup;
  create({"-quiet", "-srcfolder", "src", "-volname", "a/b:c", "-uid", "0",
          "-gid", "80", "-mode", "1775", "out"});
  std::string listing = harness::listImage("out.dmg");
  CHECK_CONTAINS(listing, "volume a/b/c ");
  CHECK_CONTAINS(listing, "D . mode=41775 uid=0 gid=80 ");

  create({"-quiet", "-ov", "-srcfolder", "src", "-volname", "", "out"});
  CHECK_CONTAINS(harness::listImage("out.dmg"), "volume untitled ");

  CHECK_CONTAINS(failure({"-ov", "-srcfolder", "src", "-volname",
                          std::string(256, 'v'), "out"}),
                 "hdiutil: create failed - ");
}

TEST("create writes a disk without a partition map and of a given size") {
  const Setup setup;
  create({"-quiet", "-srcfolder", "src", "-layout", "NONE", "-size", "1m",
          "none"});
  std::string listing = harness::listImage("none.dmg");
  CHECK_CONTAINS(listing, "sectors=2048 variant=2\n");
  CHECK_CONTAINS(listing, "name=whole disk (Apple_HFS : 0)\n");

  create({"-quiet", "-srcfolder", "src", "-megabytes", "2", "gpt"});
  listing = harness::listImage("gpt.dmg");
  CHECK_CONTAINS(listing, "sectors=4096 variant=1\n");
  CHECK_CONTAINS(listing, "table 3 sector=40 sectors=4016 ");

  create({"-quiet", "-ov", "-srcfolder", "src", "-sectors", "4096", "gpt"});
  CHECK_CONTAINS(harness::listImage("gpt.dmg"), "sectors=4096 ");

  CHECK_EQ(failure({"-srcfolder", "src", "-size", "64k", "small"}),
           failed("No space left on device"));
  CHECK_EQ(failure({"-srcfolder", "src", "-size", "40b", "small"}),
           failed("No space left on device"));
  CHECK(!exists("small.dmg"));
}

// The size of a UDRW image, which is the disk itself.
size_t rawSize(const std::string &path) {
  std::string disk;
  REQUIRE(ut::readFile(path, disk));
  return disk.size();
}

TEST("create takes the sizes as Apple's tool does") {
  const Setup setup;
  // Bytes without a unit, b for sectors, powers of 1024, rounded down.
  const std::pair<std::string, size_t> sizes[] = {
      {"1048576", 1048576}, {"1000000", 999936},  {"2000b", 1024000},
      {"1.5m", 1572864},    {".5m", 524288},      {"1.m", 1048576},
      {"10MB", 10485760},   {"1024KiB", 1048576}, {"0.001g", 1073664},
      {"0.999999999999999999999m", 1048064}};

  for (const std::pair<std::string, size_t> &size : sizes) {
    ut::Context context(size.first);
    create({"-quiet", "-ov", "-size", size.first, "-layout", "NONE",
            "plain"});
    CHECK_EQ(rawSize("plain.dmg"), size.second);
  }

  create({"-quiet", "-ov", "-sectors", "2048.9", "-layout", "NONE", "plain"});
  CHECK_EQ(rawSize("plain.dmg"), 1048576u);
  create({"-quiet", "-ov", "-megabytes", "1.5", "-layout", "NONE", "plain"});
  CHECK_EQ(rawSize("plain.dmg"), 1572864u);

  for (const char *size : {"511", "1.5q", "1,5m", "1 m", "100s", "1bb", ".m",
                           "0.0001k", "1e3"})
    CHECK_CONTAINS(failure({"-size", size, "-layout", "NONE", "no"}),
                   "Invalid argument");
}

TEST("create stores the chunks as -imagekey asks") {
  const Setup setup;
  write("src/text", std::string(100000, 't'));
  create({"-quiet", "-srcfolder", "src", "-imagekey", "zlib-level=0",
          "-format", "UDZO", "raw"});
  CHECK_CONTAINS(harness::listImage("raw.dmg"),
                 "types=raw name=disk image (Apple_HFS : 4)\n");
  create({"-quiet", "-srcfolder", "src", "-imagekey", "zlib-level=99",
          "default"});
  CHECK_CONTAINS(harness::listImage("default.dmg"), "types=zlib name=disk");
  const harness::Result result =
      run({"-quiet", "-srcfolder", "src", "-imagekey", "ci=1", "-fsargs",
           "x", "-fs", "HFS+J", "-nocrossdevx", "a"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "warning: -imagekey ci=1 is ignored\n");
  CHECK_CONTAINS(result.err, "warning: -fsargs is ignored\n");
  CHECK_CONTAINS(result.err, "without a journal\n");
}

TEST("create writes UDRO and ULMO images") {
  const Setup setup;
  write("src/text", std::string(100000, 't'));
  create({"-quiet", "-srcfolder", "src", "-format", "udro", "raw"});
  CHECK_CONTAINS(harness::listImage("raw.dmg"),
                 "types=raw name=disk image (Apple_HFS : 4)\n");
  create({"-quiet", "-srcfolder", "src", "-format", "ULMO", "xz"});
  CHECK_CONTAINS(harness::listImage("xz.dmg"),
                 "types=xz name=disk image (Apple_HFS : 4)\n");
}

TEST("create writes UDBZ images") {
  const Setup setup;
  write("src/text", std::string(100000, 't'));
  create({"-quiet", "-srcfolder", "src", "-format", "udbz", "bz"});
  CHECK_CONTAINS(harness::listImage("bz.dmg"),
                 "types=bzip2 name=disk image (Apple_HFS : 4)\n");
  // -imagekey is for zlib; 0 does not store the blocks of bzip2.
  create({"-quiet", "-srcfolder", "src", "-format", "UDBZ", "-imagekey",
          "zlib-level=0", "bz0"});
  CHECK_CONTAINS(harness::listImage("bz0.dmg"), "types=bzip2 name=disk");
}

TEST("create writes ULFO images where LZFSE is part of the build") {
  const Setup setup;
  write("src/text", std::string(100000, 't'));

  if (!compress::lzfseAvailable()) {
    CHECK_EQ(failure({"-srcfolder", "src", "-format", "ULFO", "out"}),
             failed("-format ULFO: " +
                    std::string(compress::lzfseUnavailableReason())));
    return;
  }

  create({"-quiet", "-srcfolder", "src", "-format", "ULFO", "out"});
  archive::FileSource file;
  image::UdifImage reader;
  std::string error;
  REQUIRE(file.open("out.dmg", error));
  REQUIRE(reader.open(file, error));
  bool found = false;

  for (const image::UdifBlock &block : reader.blocks())
    found = found || block.type == image::UDIF_LZFSE;

  CHECK(found);
  std::vector<uint8_t> disk(static_cast<size_t>(reader.size()));
  CHECK(reader.read(0, disk.data(), disk.size(), error));
}

TEST("create writes an image whose name is as long as names can be") {
  const Setup setup;
  const std::string name(251, 'n');
  create({"-quiet", "-srcfolder", "src", name});
  CHECK(exists(name + ".dmg"));
}

TEST("create adds .dmg and replaces an image only with -ov") {
  const Setup setup;
  create({"-quiet", "-srcfolder", "src", "-o", "Out.DMG"});
  CHECK(exists("Out.DMG"));
  CHECK_EQ(failure({"-srcfolder", "src", "Out.DMG"}), failed("File exists"));
  create({"-quiet", "-ov", "-anyowners", "-noatomic", "-verbose",
          "-srcfolder", "src", "Out.DMG"});
  makeFolder("folder.dmg");
  CHECK_EQ(failure({"-ov", "-srcfolder", "src", "folder"}),
           failed("folder.dmg: Is a directory"));
  CHECK_EQ(failure({"-srcfolder", "src", "missing/out"}),
           failed("cannot create a file in 'missing': No such file or "
                  "directory"));
}

TEST("create says what is wrong with the command line") {
  const Setup setup;
  const std::string unknown = failure({"-bogus", "-srcfolder", "src", "out"});
  CHECK_CONTAINS(unknown, "hdiutil: create: unknown option \"-bogus\"\n"
                          "Usage: ");
  CHECK_CONTAINS(failure({"-srcfolder", "src"}),
                 "hdiutil: create: image name parameter missing\nUsage: ");
  CHECK_CONTAINS(failure({"-srcfolder", "src", "a", "b"}),
                 "only one image can be given");
  CHECK_CONTAINS(failure({"-srcfolder", "src", "", "b"}),
                 "hdiutil: create: the image name is empty\nUsage: ");
  CHECK_CONTAINS(failure({"out", "-srcfolder"}), "needs a value");
  CHECK_EQ(failure({"out"}),
           failed("Invalid argument (-size or -srcfolder is needed)"));
  CHECK_EQ(failure({"-size", "1m", "-type", "SPARSE", "out"}),
           failed("-type SPARSE is not supported"));
  CHECK_EQ(failure({"-srcfolder", "none", "out"}),
           failed("none: No such file or directory"));
  CHECK_EQ(failure({"-srcfolder", "src", "-format", "XXXX", "out"}),
           failed("Function not implemented (-format XXXX)"));
  CHECK_EQ(failure({"-srcfolder", "src", "-format", "UDTO", "out"}),
           failed("-format UDTO is not supported"));
  CHECK_EQ(failure({"-srcfolder", "src", "-fs", "HFSX", "out"}),
           failed("-fs HFSX is not supported; only HFS+ and APFS are"));
  CHECK_EQ(failure({"-srcfolder", "src", "-fs", "APFSX", "out"}),
           failed("Invalid argument (-fs APFSX)"));
  CHECK_EQ(failure({"-srcfolder", "src", "-fs", "NTFS", "out"}),
           failed("Invalid argument (-fs NTFS)"));
  CHECK_EQ(failure({"-srcfolder", "src", "-layout", "SPUD", "out"}),
           failed("Invalid argument (-layout SPUD)"));
  CHECK_EQ(failure({"-srcfolder", "src", "-encryption", "out"}),
           failed("-encryption is not supported"));
  CHECK_EQ(failure({"-srcfolder", "src", "-nocrossdev", "out"}),
           failed("-nocrossdev is not supported"));

  for (const char *size : {"0", "1x", "", "-1", "999999999999t"})
    CHECK_CONTAINS(failure({"-srcfolder", "src", "-size", size, "out"}),
                   "Invalid argument");

  CHECK_CONTAINS(failure({"-srcfolder", "src", "-mode", "8", "out"}),
                 "Invalid argument");
  CHECK(!exists("out.dmg"));
}

TEST("create makes APFS volumes") {
  const Setup setup;
  create({"-quiet", "-srcfolder", "src", "-fs", "apfs", "out"});
  const std::string listing = harness::listImage("out.dmg");
  CHECK_CONTAINS(listing,
                 "types=zlib,ignore name=disk image (Apple_APFS : 4)\n");
  CHECK_CONTAINS(listing, "blocks=");

  Volume volume(ut::tmpDir() + "/volume.raw");
  CHECK_EQ(volume.info.name, "src");
  CHECK(!volume.info.caseSensitive);
  CHECK_EQ(volume.entries.size(), 6u);
  CHECK_EQ(volume.entries["hello.txt"].mode, 0100640u);
  CHECK_EQ(volume.entries["hello.txt"].mtime, Time);
  CHECK_EQ(volume.read("hello.txt"), "hello\n");
  CHECK_EQ(volume.entries["sub"].mode, 040700u);
  CHECK_EQ(volume.entries["sub/.hidden"].mode, 0104755u);
  CHECK_EQ(volume.entries["sub/empty"].size, 0u);
  CHECK_EQ(volume.entries["sub/link"].mode, 0120755u);
  CHECK_EQ(volume.read("sub/.hidden"), "x");
  CHECK_EQ(volume.read(".DS_Store"), "ds");
}

TEST("create takes the name, size and layout of an APFS volume") {
  const Setup setup;
  create({"-quiet", "-srcfolder", "src", "-fs", "Case-sensitive APFS",
          "-volname", "a:b/c", "-layout", "NONE", "-sectors", "8001", "out"});
  const std::string listing = harness::listImage("out.dmg");
  CHECK_CONTAINS(listing, "sectors=8001 ");
  CHECK_CONTAINS(listing, "blocks=1000 ");
  Volume volume(ut::tmpDir() + "/volume.raw");
  CHECK_EQ(volume.info.name, "a:b/c");
  CHECK(volume.info.caseSensitive);
  CHECK_EQ(volume.read("hello.txt"), "hello\n");

  create({"-quiet", "-srcfolder", "src", "-fs", "APFS", "-size", "20m",
          "sized"});
  CHECK_CONTAINS(harness::listImage("sized.dmg"), "sectors=40960 ");

  for (const char *layout : {"NONE", "GPTSPUD"}) {
    CHECK_EQ(failure({"-srcfolder", "src", "-fs", "APFS", "-layout", layout,
                      "-sectors", "100", "small"}),
             failed("No space left on device"));
  }

  CHECK(!exists("small.dmg"));
}

TEST("names that differ only in case need a case-sensitive volume") {
  const Setup setup;
  // Two folders, as the file system of the sources may not tell the names
  // apart.
  makeFolder("other");
  write("other/Hello.txt", "x");
  CHECK_CONTAINS(failure({"-srcfolder", "src/hello.txt", "-srcfolder",
                          "other/Hello.txt", "-fs", "APFS", "out"}),
                 "the two names are the same on this volume");
  create({"-quiet", "-srcfolder", "src/hello.txt", "-srcfolder",
          "other/Hello.txt", "-fs", "Case-sensitive APFS", "out"});
  harness::listImage("out.dmg");
  Volume volume(ut::tmpDir() + "/volume.raw");
  CHECK_EQ(volume.entries.size(), 2u);
}

TEST("create with SOURCE_DATE_EPOCH makes the same APFS image again") {
  const Setup setup;
  REQUIRE(setenv("SOURCE_DATE_EPOCH", "1500000000", 1) == 0);
  create({"-quiet", "-srcfolder", "src", "-fs", "APFS", "one"});
  setTime("src/sub/empty", 1600000000);
  create({"-quiet", "-srcfolder", "src", "-fs", "APFS", "two"});
  std::string one, two;
  REQUIRE(ut::readFile("one.dmg", one));
  REQUIRE(ut::readFile("two.dmg", two));
  CHECK(one == two);
  REQUIRE(unsetenv("SOURCE_DATE_EPOCH") == 0);
}

TEST("create with SOURCE_DATE_EPOCH makes the same image again") {
  const Setup setup;
  REQUIRE(setenv("SOURCE_DATE_EPOCH", "1500000000", 1) == 0);
  create({"-quiet", "-srcfolder", "src", "one"});
  setTime("src/sub/empty", 1600000000);
  create({"-quiet", "-srcfolder", "src", "two"});
  std::string one, two;
  REQUIRE(ut::readFile("one.dmg", one));
  REQUIRE(ut::readFile("two.dmg", two));
  CHECK(one == two);
  const std::string listing = harness::listImage("one.dmg");
  // Later times are lowered to it, earlier ones kept.
  CHECK_CONTAINS(listing, "D . " + meta(040750) + " mtime=1500000000");
  CHECK_CONTAINS(listing, "mtime=1000000000 size=6");
  CHECK_CONTAINS(listing, "F sub/empty " + meta(0100644) +
                              " mtime=1500000000");

  REQUIRE(setenv("SOURCE_DATE_EPOCH", "now", 1) == 0);
  CHECK_CONTAINS(failure({"-srcfolder", "src", "three"}),
                 "SOURCE_DATE_EPOCH");
  REQUIRE(unsetenv("SOURCE_DATE_EPOCH") == 0);
}

TEST("create writes the creation date of an HFS+ volume in local time") {
  const Setup setup;
  std::string zone;
  const bool hasZone = platform::getEnvironment("TZ", zone);
  // Two hours ahead of UTC.
  REQUIRE(setenv("TZ", "TST-2", 1) == 0);
  create({"-quiet", "-srcfolder", "src", "local"});
  REQUIRE(setenv("SOURCE_DATE_EPOCH", "1500000000", 1) == 0);
  create({"-quiet", "-srcfolder", "src", "epoch"});
  REQUIRE(unsetenv("SOURCE_DATE_EPOCH") == 0);
  REQUIRE((hasZone ? setenv("TZ", zone.c_str(), 1) : unsetenv("TZ")) == 0);

  for (const char *name : {"local", "epoch"}) {
    harness::listImage(std::string(name) + ".dmg");
    std::string volume;
    REQUIRE(ut::readFile(ut::tmpDir() + "/volume.raw", volume));
    REQUIRE(volume.size() > 1536);
    const uint8_t *header =
        reinterpret_cast<const uint8_t *>(volume.data()) + 1024;
    CHECK_EQ(util::readBE32(header + 16) - util::readBE32(header + 20),
             name == std::string("local") ? 7200u : 0u);
  }
}

TEST("create keeps the names of a hard linked file together") {
  const Setup setup;
  REQUIRE(link("src/hello.txt", "src/sub/again") == 0);
  write("other", "x");
  REQUIRE(link("other", "other too") == 0);
  create({"-quiet", "-srcfolder", "src", "out"});
  std::string listing = harness::listImage("out.dmg");
  CHECK_CONTAINS(listing, "F hello.txt " + meta(0100640) +
                              " mtime=1000000000");
  CHECK_CONTAINS(listing, "F sub/again " + meta(0100640) +
                              " mtime=1000000000");
  CHECK_CONTAINS(listing, "links=2 inode=");
  CHECK_EQ(dataOf(listing, "hello.txt"), "68656c6c6f0a");
  CHECK_EQ(dataOf(listing, "sub/again"), "68656c6c6f0a");

  // Also across several sources.
  create({"-quiet", "-srcfolder", "other", "-srcfolder", "other too", "two"});
  listing = harness::listImage("two.dmg");
  CHECK_CONTAINS(listing, "links=2 inode=");
  CHECK_EQ(dataOf(listing, "other"), "78");
  CHECK_EQ(dataOf(listing, "other too"), "78");
}

TEST("create keeps extended attributes, Finder information and forks") {
  const Setup setup;
  const std::vector<uint8_t> small = {'v', 'a', 'l'};
  // Above the size of an inline attribute; ext4 holds little more for a file.
  std::vector<uint8_t> large(3900);

  for (size_t i = 0; i < large.size(); ++i)
    large[i] = static_cast<uint8_t>(i * 7);

  std::vector<uint8_t> info(32, 0);
  memcpy(info.data(), "TEXTttxt", 8);

  if (!platform::writeEntryAttribute("src/hello.txt", "small", small))
    SKIP("no extended attributes here");

  REQUIRE(platform::writeEntryAttribute("src/sub/empty", "large", large));
  REQUIRE(platform::writeEntryAttribute("src/hello.txt",
                                        "com.apple.FinderInfo", info));
  REQUIRE(platform::writeEntryAttribute("src/sub/.hidden",
                                        "com.apple.ResourceFork", large));
  REQUIRE(platform::writeEntryAttribute("src/sub", "folder", small));
  // Those of the source folder are not those of the root.
  REQUIRE(platform::writeEntryAttribute("src", "root", small));
  create({"-quiet", "-srcfolder", "src", "out"});
  std::string listing = harness::listImage("out.dmg");
  CHECK_CONTAINS(listing, "A hello.txt small 3 76616c inline\n");
  CHECK_CONTAINS(listing, "A sub/empty large 3900 sha256:");
  CHECK_CONTAINS(listing, " fork\n");
  CHECK_CONTAINS(listing, "A sub folder 3 76616c inline\n");
  CHECK_CONTAINS(listing, "finder=5445585474747874");
  CHECK_CONTAINS(listing, " rsrc=3900:sha256:");
  CHECK(listing.find("A . root") == std::string::npos);
  CHECK(listing.find("com.apple.") == std::string::npos);

  // A file as a source has its attributes, also through a link.
  REQUIRE(ut::makeSymlink("src/hello.txt", "alias"));
  create({"-quiet", "-srcfolder", "alias", "file"});
  listing = harness::listImage("file.dmg");
  CHECK_CONTAINS(listing, "A hello.txt small 3 76616c inline\n");

  // macOS does not store another size.
  info.resize(31);

  if (platform::writeEntryAttribute("src/hello.txt", "com.apple.FinderInfo",
                                    info))
    CHECK_EQ(failure({"-srcfolder", "src", "bad"}),
             failed("src/hello.txt: com.apple.FinderInfo does not have 32 "
                    "bytes"));
}

TEST("create refuses the resource fork of a folder") {
  const Setup setup;
  const std::vector<uint8_t> fork = {'f', 'o', 'r', 'k'};

  if (!platform::writeEntryAttribute("src/sub", "com.apple.ResourceFork",
                                     fork))
    SKIP("no extended attributes here");

  CHECK_EQ(failure({"-srcfolder", "src", "out"}),
           failed("src/sub: the resource fork of a folder or link cannot be "
                  "stored"));
  CHECK(!exists("out.dmg"));
}

// Its contents become the volume, without its other attributes.
TEST("create refuses the resource fork of the source folder") {
  const Setup setup;
  const std::vector<uint8_t> fork = {'f', 'o', 'r', 'k'};

  if (!platform::writeEntryAttribute("src", "com.apple.ResourceFork", fork))
    SKIP("no extended attributes here");

  CHECK_CONTAINS(failure({"-srcfolder", "src", "out"}),
                 "/src: the resource fork of a folder or link cannot be "
                 "stored");
  CHECK(!exists("out.dmg"));
}

TEST("create leaves the image out of its source folder") {
  const Setup setup;
  create({"-quiet", "-srcfolder", "src", "src/inner"});
  const harness::Result result = harness::runTool(
      {"create", "-quiet", "-ov", "-srcfolder", "src", "src/inner"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "hdiutil: create: warning: src/inner.dmg: left out of "
                       "the volume, as the image replaces it\n");
  CHECK_CONTAINS(harness::listImage("src/inner.dmg"), "files=5 folders=1\n");

  REQUIRE(link("src/inner.dmg", "src/other") == 0);
  CHECK_CONTAINS(failure({"-ov", "-srcfolder", "src", "src/inner"}),
                 ": the image is also a source\n");
  CHECK_EQ(failure({"-ov", "-srcfolder", "src/inner.dmg", "src/inner"}),
           failed("src/inner.dmg: the image is also a source"));
}

TEST("create names what cannot be put into a volume") {
  const Setup setup;
  makeFolder("fifo");
  REQUIRE(mkfifo("fifo/pipe", 0644) == 0);
  CHECK_EQ(failure({"-srcfolder", "fifo", "out"}),
           failed("fifo/pipe: not a file, folder or symbolic link"));
  CHECK_EQ(failure({"-srcfolder", "fifo/pipe", "out"}),
           failed("fifo/pipe: not a file or folder"));

#ifndef __APPLE__
  // APFS refuses such names itself.
  makeFolder("case");
  write("case/a", "");
  write("case/A", "");
  const std::string same = failure({"-srcfolder", "case", "out"});
  CHECK_CONTAINS(same, "a");
  CHECK_CONTAINS(same, "A");

  makeFolder("bytes");
  write("bytes/\377", "");
  CHECK_CONTAINS(failure({"-srcfolder", "bytes", "out"}), "UTF-8");
#endif

  if (getuid() != 0) {
    write("src/secret", "x", 0);
    CHECK_EQ(failure({"-srcfolder", "src", "out"}),
             failed("src/secret: Permission denied"));
    // Nothing of an empty file is read, but it has to be readable.
    ut::removeAll("src/secret");
    write("src/secret", "", 0);
    CHECK_EQ(failure({"-srcfolder", "src", "out"}),
             failed("src/secret: Permission denied"));
  }

  CHECK(!exists("out.dmg"));
}

TEST("create prints a property list and the progress") {
  const Setup setup;
  const harness::Result result =
      run({"-plist", "-puppetstrings", "-srcfolder", "src", "out"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out.compare(0, 18, "PERCENT:-1.000000\n"), 0);
  CHECK_CONTAINS(result.out, "PERCENT:100.000000\n<?xml ");
  CHECK_CONTAINS(result.out, "<string>" + platform::getRealPath(setup.dir) +
                                 "/out.dmg</string>");

  // ".." behind a link leaves the folder that the link points to.
  makeFolder("a");
  makeFolder("a/b");
  REQUIRE(ut::makeSymlink("a/b", "into"));
  CHECK_EQ(run({"-srcfolder", "src", "into/../up"}).out,
           "created: " + platform::getRealPath(setup.dir) + "/a/up.dmg\n");
}

TEST("hdiutil prints its usage and refuses other verbs") {
  harness::Result result = harness::runTool({"help"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Usage: hdiutil create ");
  CHECK_CONTAINS(result.out, "hdiutil verify ");
  result = harness::runTool({"--help"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "hdiutil help | -help | --help | --version");
  result = harness::runTool({"--version"});
  CHECK_CONTAINS(result.out, "OSXCross hdiutil");
  result = harness::runTool({});
  CHECK_EQ(result.status, 1);
  result = harness::runTool({"attach", "x.dmg"});
  CHECK_EQ(result.err, "hdiutil: attach is not supported\n");
  result = harness::runTool({"frobnicate"});
  CHECK_CONTAINS(result.err, "unknown verb \"frobnicate\"");
}

TEST("create makes empty images that can be written to") {
  const Setup setup;
  create({"-quiet", "-size", "4m", "-volname", "Blank", "plain"});
  std::string raw;
  REQUIRE(ut::readFile("plain.dmg", raw));
  CHECK_EQ(raw.size(), 4u * 1024 * 1024);
  // The sectors without a container: convert takes them as a raw disk.
  REQUIRE(harness::runTool({"convert", "plain.dmg", "-format", "UDZO", "-o",
                            "packed", "-quiet"})
              .status == 0);
  const std::string listing = harness::listImage("packed.dmg");
  CHECK_CONTAINS(listing, "\nvolume Blank block=4096 ");
  CHECK_CONTAINS(listing, " files=0 folders=0\nD . mode=40755 uid=" +
                              std::to_string(getuid()) + " gid=" +
                              std::to_string(getgid()) + " ");
}

TEST("create makes empty images of every file system, layout and format") {
  const Setup setup;
  const std::vector<std::string> systems = {"HFS+", "APFS",
                                            "Case-sensitive APFS"};

  for (const std::string &system : systems) {
    for (const char *layout : {"GPTSPUD", "NONE"}) {
      ut::Context context(system + " " + layout);
      create({"-quiet", "-ov", "-size", "20m", "-fs", system, "-layout",
              layout, "-format", "UDZO", "-uid", "7", "-gid", "8", "-mode",
              "700", "empty"});
      const std::string listing = harness::listImage("empty.dmg");

      // Without a partition map the image is the volume.
      if (std::string(layout) == "NONE")
        CHECK_CONTAINS(listing, "sectors=40960 variant=2");
      else
        CHECK_CONTAINS(listing, "sectors=40960 variant=1");

      // hfs-check.py prints the root folder; for APFS the reader of common/
      // tells the name and that the volume is empty.
      if (system == "HFS+") {
        CHECK_CONTAINS(listing, " mode=40700 uid=7 gid=8 ");
      } else {
        const Volume volume(ut::tmpDir() + "/volume.raw");
        CHECK_EQ(volume.info.name, "untitled");
        CHECK(volume.entries.empty());
      }
    }
  }

  // The smallest sizes in sectors that the writers take, and one less.
  const struct {
    const char *system;
    const char *layout;
    unsigned sectors;
  } smallest[] = {{"HFS+", "NONE", 536},
                  {"HFS+", "GPTSPUD", 609},
                  {"APFS", "NONE", 728},
                  {"APFS", "GPTSPUD", 801},
                  {"Case-sensitive APFS", "NONE", 728},
                  {"Case-sensitive APFS", "GPTSPUD", 801}};

  for (const auto &size : smallest) {
    ut::Context context(std::string(size.system) + " " + size.layout);
    const auto args = [&](unsigned sectors, const char *name) {
      return std::vector<std::string>{
          "-quiet",    "-ov",       "-fs",
          size.system, "-layout",   size.layout,
          "-size",     std::to_string(sectors) + "b", name};
    };
    create(args(size.sectors, "least"));
    CHECK_EQ(failure(args(size.sectors - 1, "tiny")),
             failed("No space left on device"));
    CHECK(!exists("tiny.dmg"));
  }
}

TEST("create of an empty image is the same with SOURCE_DATE_EPOCH") {
  const Setup setup;
  REQUIRE(setenv("SOURCE_DATE_EPOCH", "1000000000", 1) == 0);

  for (const char *system : {"HFS+", "APFS"}) {
    ut::Context context(system);
    create({"-quiet", "-ov", "-size", "10m", "-fs", system, "one"});
    create({"-quiet", "-ov", "-size", "10m", "-fs", system, "two"});
    std::string one, two;
    REQUIRE(ut::readFile("one.dmg", one));
    REQUIRE(ut::readFile("two.dmg", two));
    CHECK(one == two);
  }

  unsetenv("SOURCE_DATE_EPOCH");
}
