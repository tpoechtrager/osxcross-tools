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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

// diskutil image create. The images are read by the scripts of
// common/tests/scripts, which share nothing with the writers. The behavior and
// the messages are those of Apple's diskutil on macOS 27.

#include <sys/stat.h>
#include <unistd.h>

#include <functional>
#include <sstream>

#include "common/base/platform/attributes.h"
#include "common/base/platform/platform.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/diskimage/convert.h"
#include "common/formats/image/volume.h"
#include "common/tests/harness/image.h"
#include "common/tests/harness/python.h"
#include "create/create.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const std::string Failed = "Error: Failed to create disk image: ";

void write(const std::string &path, const std::string &content) {
  REQUIRE(ut::writeFile(path, content));
}

std::string read(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

bool exists(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, false, info);
}

// A folder "src" to make images of, in the current directory.
struct Setup {
  Setup() : dir(ut::tmpDir() + "/create") {
    ut::removeAll(dir);
    REQUIRE(ut::makeDirs(dir + "/src/sub"));
    write(dir + "/src/a", "hello");
    REQUIRE(chdir(dir.c_str()) == 0);
  }

  std::string dir;
};

harness::Result runCreate(std::vector<std::string> args) {
  args.insert(args.begin(), {"image", "create"});
  return harness::runTool(args);
}

void succeed(const std::vector<std::string> &args) {
  const harness::Result result = runCreate(args);
  CHECK_EQ(result.status, 0);
}

// The message of a command that has to fail after it was accepted.
std::string failure(const std::vector<std::string> &args) {
  const harness::Result result = runCreate(args);
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "\n");
  return result.err;
}

// The volume of the image, checked.
std::string volumeName(const std::string &image) {
  harness::listImage(image);
  return harness::Volume(ut::tmpDir() + "/volume.raw").info.name;
}

// The partition of a raw disk, as a file.
std::string partition(const std::string &path) {
  const std::string disk = read(path);
  REQUIRE(disk.size() > 1024 + 48);
  uint64_t first = 0, last = 0;

  for (int i = 7; i >= 0; --i) {
    first = first << 8 | static_cast<uint8_t>(disk[1024 + 32 + i]);
    last = last << 8 | static_cast<uint8_t>(disk[1024 + 40 + i]);
  }

  const std::string out = ut::tmpDir() + "/partition";
  write(out, disk.substr(first * 512, (last - first + 1) * 512));
  return out;
}

} // unnamed namespace

TEST("from a folder makes an APFS volume of what Apple's tool takes") {
  harness::requirePython();
  const Setup setup;
  REQUIRE(link("src/a", "src/b") == 0);
  REQUIRE(mkfifo("src/pipe", 0644) == 0);
  write("src/.DS_Store", "ds");
  write("src/sub/.DS_Store", "ds");
  const harness::Result result = runCreate({"from", "src", "a"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "\na.dmg created\n");
  CHECK_CONTAINS(result.err, "[100\xc2\xa0% completed] ");

  CHECK_CONTAINS(
      (harness::runTool({"image", "info", "a.dmg"}).out),
      compress::lzfseAvailable() ? "Type: lzfse" : "Type: zlib");
  // The checker of the tests does not read LZFSE.
  succeed({"from", "a.dmg", "c", "-f", "UDZO"});
  harness::listImage("c.dmg");
  const harness::Volume volume(ut::tmpDir() + "/volume.raw");
  CHECK_EQ(volume.info.name, "src");
  std::string names;

  for (const auto &entry : volume.entries) {
    names += entry.first + " ";
  }

  CHECK_EQ(names, "a b sub sub/.DS_Store ");
  // Two files, not two names of one.
  CHECK(volume.entries.at("a").fileId != volume.entries.at("b").fileId);
}

TEST("from takes the volume name and the format") {
  harness::requirePython();
  const Setup setup;
  const std::string longName(126, 'x');
  const std::string given = " " + longName + "\xc3\xa4yz ";
  succeed({"from", "src", "v.dmg", "--volumeName", given,
           "--format=udro"});
  CHECK_EQ(volumeName("v.dmg"), longName);
  succeed({"from", "src/sub/..", "w.img", "-f", "RAW"});
  CHECK_EQ(harness::Volume(partition("w.img")).info.name, "src");
}

TEST("from says what it cannot do") {
  const Setup setup;
  harness::Result result = runCreate({"from", "missing", "x"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, "Error: Source path not found: missing\n");

  result = runCreate({"from", "src", "x", "--format", "UDBZ"});
  CHECK_EQ(result.status, 64);
  CHECK_CONTAINS(result.err, "Error: Invalid format 'UDBZ'. Valid formats "
                             "are: ASIF, RAW, UDRO, UDSB, UDZO, ULFO, ULMO\n"
                             "Usage: diskutil image create from [--encrypt]");
  CHECK_CONTAINS(result.err,
                 "  See 'diskutil image create from --help' for more "
                 "information.\n");
  CHECK_EQ(runCreate({"from", "src"}).status, 64);
  CHECK_EQ(runCreate({"from", "src", "x", "y"}).status, 64);
  CHECK_EQ(runCreate({"from", "src", "x", "--bogus"}).status, 64);
  CHECK_CONTAINS((runCreate({"from", "src", "x", "--volumeName", ""}).err),
                 "The value '' is invalid for '--volumeName <volumeName>'");

  for (const std::vector<std::string> &args :
       std::vector<std::vector<std::string> >{
           {"--format", "ASIF", "x"}, {"x.asif"}, {"x.sparsebundle"},
           {"--encrypt", "x"}}) {
    std::vector<std::string> command = {"from", "src"};
    command.insert(command.end(), args.begin(), args.end());
    CHECK_CONTAINS(runCreate(command).err, " not supported");
  }

  CHECK_EQ(runCreate({"from", "src", "x", "--shadow", "s"}).err,
           "Error: Create with shadow is not an option when creating from "
           "folder\n");
  CHECK_EQ(runCreate({"from", "disk3", "x"}).status, 1);
  CHECK(!exists("x"));
  CHECK(!exists("x.dmg"));
}

TEST("from replaces only a file that is not in the source") {
  const Setup setup;
  write("old.dmg", "old");
  succeed({"from", "src", "old"});
  CHECK(read("old.dmg") != "old");

  REQUIRE(ut::makeDirs("folder.dmg"));
  REQUIRE(ut::makeSymlink("folder.dmg", "to-folder.dmg"));
  write("target", "target");
  REQUIRE(ut::makeSymlink("target", "link.dmg"));
  const std::string isDirectory =
      Failed + "The operation couldn\xe2\x80\x99t be completed. Is a "
               "directory\n";
  CHECK_EQ(failure({"from", "src", "folder"}), isDirectory);
  CHECK_EQ(failure({"from", "src", "to-folder"}), isDirectory);
  CHECK_CONTAINS(failure({"from", "src", "link"}), "symbolic link");
  CHECK_EQ(read("target"), "target");
  CHECK_CONTAINS(failure({"from", "src", "none/x"}),
                 "No such file or directory");

  // In the source folder, also where it is left out or reached by a link.
  REQUIRE(ut::makeDirs("src/.Trashes"));
  REQUIRE(ut::makeSymlink("src/.Trashes", "way"));

  for (const char *path :
       {"src/inside.dmg", "src/.Trashes/old.dmg", "way/old.dmg"}) {
    write(path, "inside");
    REQUIRE(chmod(path, 0640) == 0);
    CHECK_CONTAINS(failure({"from", "src", path}),
                   "the image is a file of the source folder");
    CHECK_EQ(read(path), "inside");
    platform::FileInfo info;
    REQUIRE(platform::getFileInfo(path, false, info));
    CHECK_EQ(info.mode, 0640u);
    CHECK_EQ(info.linkCount, 1u);
  }

  // A new image inside the folder is not part of itself.
  succeed({"from", "src", "src/new"});
}

TEST("from an image converts it, also in place where Apple's tool does") {
  harness::requirePython();
  const Setup setup;
  succeed({"from", "src", "a", "--format", "UDRO"});
  const std::string disk = harness::readDisk("a.dmg");
  REQUIRE(chmod("a.dmg", 0600) == 0);
  succeed({"from", "a.dmg", "a.dmg", "--format", "UDZO", "--volumeName", "no"});
  CHECK_EQ(volumeName("a.dmg"), "src");
  CHECK(harness::readDisk("a.dmg") == disk);
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo("a.dmg", false, info));
  CHECK_EQ(info.mode, 0600u);
  const std::string converted = read("a.dmg");
  CHECK_EQ(failure({"from", "a.dmg", "a.dmg"}),
           Failed + "in-place conversion from this image format is not "
                    "supported\n");
  CHECK_EQ(failure({"from", "a.dmg", "./a.dmg", "--format", "RAW"}),
           Failed + "in-place conversion into this image format is not "
                    "supported\n");
  CHECK(read("a.dmg") == converted);
  REQUIRE(platform::getFileInfo("a.dmg", false, info));
  CHECK_EQ(info.mode, 0600u);
  CHECK_EQ(info.linkCount, 1u);

  succeed({"from", "a.dmg", "r", "--format", "RAW"});
  REQUIRE(link("r.dmg", "hard.dmg") == 0);
  const std::string raw = read("r.dmg");
  CHECK_CONTAINS(failure({"from", "r.dmg", "hard.dmg"}), "is the input");
  CHECK(read("r.dmg") == raw);
  platform::FileInfo other;
  REQUIRE(platform::getFileInfo("r.dmg", false, info));
  REQUIRE(platform::getFileInfo("hard.dmg", false, other));
  CHECK_EQ(info.file, other.file);
  CHECK_EQ(info.linkCount, 2u);
  REQUIRE(unlink("hard.dmg") == 0);
  succeed({"from", "r.dmg", "r.dmg", "--format", "UDZO"});
  harness::listImage("r.dmg");
  CHECK(harness::readDisk("r.dmg") == raw);
  CHECK(raw == disk);

  // Every file of whole sectors is a raw disk, others are not.
  write("zeros", std::string(4096, 0));
  succeed({"from", "zeros", "z"});
  write("short", "short");
  CHECK_CONTAINS(failure({"from", "short", "s"}),
                 "The disk image is corrupted");
}

TEST("blank makes an empty APFS volume or a disk of zeros") {
  harness::requirePython();
  const Setup setup;
  harness::Result result = runCreate({"blank", "--size", "1m", "b"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "\nb.dmg created\n");
  CHECK_EQ(result.err, "");
  CHECK_EQ(read("b.dmg").size(), 999936u);
  const harness::Volume volume(partition("b.dmg"));
  CHECK_EQ(volume.info.name, "untitled");

  succeed({"blank", "--fs", "none", "--size=40960", "n.img"});
  CHECK(read("n.img") == std::string(40960, 0));
  result = runCreate({"blank", "--size", "1m", "--plist", "p"});
  CHECK_CONTAINS(result.out, "<key>image-path</key>\n\t<string>p.dmg</string>");
}

TEST("blank says what it cannot do") {
  const Setup setup;
  const std::string small =
      Failed + "The operation couldn\xe2\x80\x99t be completed. No space "
               "left on device\n";
  CHECK_EQ(failure({"blank", "--size", "0", "x"}), small);
  CHECK_EQ(failure({"blank", "--size", "511", "x"}), small);
  CHECK_EQ(failure({"blank", "--size", "40448", "--fs", "None", "x"}), small);
  CHECK_CONTAINS(failure({"blank", "--size", "1e", "x"}), "File too large");
  harness::Result result = runCreate({"blank", "x"});
  CHECK_EQ(result.status, 64);
  CHECK_CONTAINS(result.err, "Missing value for '--size <size>'");
  CHECK_EQ(runCreate({"blank", "--size", "-1m", "x"}).status, 64);
  result = runCreate({"blank", "--size", "1m", "--format", "UDZO", "x"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "Error: Unknown disk image format: UDZO\n");
  CHECK_CONTAINS(
      (runCreate({"blank", "--size", "1m", "--fs", "ExFAT", "x"}).err),
      "--fs ExFAT is not supported");
  CHECK_EQ(runCreate({"blank", "--size", "1m", "--fs", "ext4", "x"}).status,
           64);
  CHECK(!exists("x.dmg"));
}

TEST("sizes are decimal unless the unit has an i") {
  const std::pair<const char *, uint64_t> sizes[] = {
      {"7", 7},           {"7b", 7},         {"2s", 1024},
      {"20m", 20000000},  {"1.5M", 1500000}, {"1kb", 1000},
      {"1MiB", 1048576},  {"100ki", 102400}, {"2g", 2000000000},
      {"1t", 1000000000000u}, {"0.5p", 500000000000000u}};

  for (const std::pair<const char *, uint64_t> &size : sizes) {
    ut::Context context(size.first);
    uint64_t bytes = 0;
    CHECK(create::parseSize(size.first, bytes));
    CHECK_EQ(bytes, size.second);
  }

  for (const char *text : {"", "m", ".5m", "1.m", "1,5m", "+1m", " 1m", "1m ",
                           "0x10", "1e6", "1bb", "1sb", "2ss", "100kbb"}) {
    ut::Context context(text);
    uint64_t bytes = 0;
    CHECK(!create::parseSize(text, bytes));
  }
}

TEST("sizes are computed without rounding errors") {
  uint64_t bytes = 0;
  const struct {
    const char *text;
    uint64_t bytes;
  } sizes[] = {
      {"0.041984m", 41984},
      {"0.0419839999m", 41983},
      {"0.041983999999999999999m", 41983},
      {"0.0400390625mi", 41984},
      {"1.000000000000000000001m", 1000000},
      {"81.99999999999999999999s", 41983},
      {"7.999999999999999999eib", UINT64_C(9223372036854775806)},
  };

  for (const auto &size : sizes) {
    REQUIRE(create::parseSize(size.text, bytes));
    CHECK_EQ(bytes, size.bytes);
  }
}

TEST("from refuses the images that only Apple's tool reads") {
  const Setup setup;
  REQUIRE(ut::makeDirs("bundle"));
  write("bundle/Info.plist",
        "<plist version=\"1.0\"><dict><key>diskimage-bundle-type</key>"
        "<string>com.apple.diskimage.sparsebundle</string></dict></plist>");
  REQUIRE(ut::makeDirs("empty.sparsebundle"));
  // The header of an ASIF image that macOS 27 made.
  const std::string header("shdw\0\0\0\x01\0\0\x02\0", 12);
  write("sparse", header + std::string(4084, 0));

  for (const char *source : {"bundle", "empty.sparsebundle"}) {
    CHECK_CONTAINS(runCreate({"from", source, "x"}).err,
                   "sparse bundle images are not supported");
    CHECK_CONTAINS((harness::runTool({"image", "info", source}).err),
                   "sparse bundle images are not supported");
  }

  CHECK_CONTAINS(runCreate({"from", "sparse", "x"}).err,
                 "ASIF images are not supported");
  CHECK_CONTAINS((harness::runTool({"image", "info", "sparse"}).err),
                 "ASIF images are not supported");
  CHECK(!exists("x.dmg"));

  // A raw disk may start with the same four bytes.
  write("raw", std::string("shdw") + std::string(4092, 0));
  succeed({"from", "raw", "r"});

  // So may the data of a UDIF image start with the whole header.
  write("headed", header + std::string(4084, 0));
  diskimage::ConvertRequest request;
  request.source = "headed";
  request.image = "u.dmg";
  request.mode = diskimage::FORCED_RAW;
  request.format.compression = image::UDIF_RAW;
  diskimage::ConvertNotes notes;
  std::string error;
  REQUIRE(diskimage::convert(request, notes, error) == diskimage::CONVERTED);
  CHECK(read("u.dmg").compare(0, header.size(), header) == 0);
  succeed({"from", "u.dmg", "v"});
  CHECK_EQ(harness::runTool({"image", "info", "u.dmg"}).status, 0);
}

// Calls 'action' when the first line was written.
class AtFirstLine : public std::stringbuf {
public:
  explicit AtFirstLine(std::function<void()> action) : action(action) {}

protected:
  int sync() override {
    if (action)
      action();

    action = nullptr;
    return 0;
  }

private:
  std::function<void()> action;
};

// The zeros of a large disk take long to write.
TEST("blank replaces only the file that was there before it wrote") {
  const Setup setup;
  create::BlankRequest request;
  request.image = "n.dmg";
  request.size = 1u << 20;
  request.noFileSystem = true;
  request.verbose = true; // the line after the first look at the image

  for (const bool there : {false, true}) {
    if (there)
      write("n.dmg", "old");
    else
      unlink("n.dmg");

    AtFirstLine buffer([] {
      write("new", "arrived");
      REQUIRE(rename("new", "n.dmg") == 0);
    });
    std::ostream err(&buffer);
    std::ostringstream out;
    create::Failure failure;
    CHECK(!create::blank(request, out, err, failure));
    CHECK_EQ(read("n.dmg"), "arrived");
  }
}

TEST("--verbose names what is made, other options change nothing") {
  const Setup setup;
  harness::Result result =
      runCreate({"blank", "--verbose", "--size", "1m", "b"});
  CHECK_EQ(result.err, "Creating disk image: b.dmg\n");
  result = runCreate(
      {"blank", "--fs", "None", "--volumeName", "x", "--size", "1m", "n"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  result = runCreate({"from", "--verbose", "b.dmg", "c", "--volumeName", "x"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err,
                 "Creating disk image: c.dmg\nSource disk image: b.dmg\n");
}
