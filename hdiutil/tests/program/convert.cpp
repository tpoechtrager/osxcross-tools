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


// hdiutil convert. The images are read by common/tests/scripts/udif-check.py,
// which shares nothing with the writers, and the sectors are compared with
// those of the source.

#include <cstring>

#include <sys/stat.h>
#include <unistd.h>

#include "common/base/platform/platform.h"
#include "common/base/udif/trailer.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/image/udif.h"
#include "common/tests/harness/python.h"
#include "common/tests/harness/image.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

harness::Result convert(std::vector<std::string> args) {
  args.insert(args.begin(), "convert");
  return harness::runTool(args);
}

// Converts and expects success without warnings.
void succeed(const std::vector<std::string> &args) {
  const harness::Result result = convert(args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.status == 0);
}

// The message of a conversion that has to fail.
std::string failure(const std::vector<std::string> &args) {
  const harness::Result result = convert(args);
  CHECK_EQ(result.status, 1);
  return result.err;
}

// A directory with an image "source.dmg" of a small volume, as the current
// one.
struct Setup {
  explicit Setup(const std::vector<std::string> &extra =
                     std::vector<std::string>())
      : dir(ut::tmpDir() + "/convert") {
    harness::requirePython();
    ut::removeAll(dir);
    REQUIRE(ut::makeDirs(dir + "/src"));
    REQUIRE(ut::writeFile(dir + "/src/text", std::string(3000000, 't')));
    std::string noise(200000, 0);
    uint32_t state = 7;

    for (char &c : noise) {
      state ^= state << 13;
      state ^= state >> 17;
      state ^= state << 5;
      c = static_cast<char>(state >> 24);
    }

    REQUIRE(ut::writeFile(dir + "/src/noise", noise));
    REQUIRE(chdir(dir.c_str()) == 0);
    std::vector<std::string> args = {"create", "-quiet", "-srcfolder", "src",
                                     "source.dmg"};
    args.insert(args.end() - 1, extra.begin(), extra.end());
    REQUIRE(harness::runTool(args).status == 0);
  }

  std::string dir;
};

std::string read(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

// All sectors of an image, as udif-check.py decodes them.
std::string sectors(const std::string &image) {
  harness::runPython(
      "import runpy, sys\n"
      "script = sys.argv[1]\n"
      "sys.argv = ['udif-check'] + sys.argv[2:]\n"
      "runpy.run_path(script, run_name='__main__')\n",
      {UT_COMMON_DIR "/tests/scripts/udif-check.py",
       platform::getAbsolutePath(image), ut::tmpDir() + "/sectors"});
  return read(ut::tmpDir() + "/sectors");
}

bool exists(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, false, info);
}

// Whether a temporary file of an image is left.
bool hasTemporary(const std::string &dir) {
  std::vector<platform::DirectoryEntry> entries;
  REQUIRE(platform::listDirectory(dir, entries));

  for (const platform::DirectoryEntry &entry : entries) {
    if (entry.name.find(".tmp-") != std::string::npos)
      return true;
  }

  return false;
}

// Changes the image "source.dmg" into 'out' with Python: 'edit' sees the
// bytes of the trailer as 'koly' and the property list as 'root'.
void edit(const std::string &out, const std::string &change) {
  harness::runPython(
      "import plistlib, struct, sys\n"
      "data = open(sys.argv[1], 'rb').read()\n"
      "koly = bytearray(data[-512:])\n"
      "at, length = struct.unpack('>QQ', koly[216:232])\n"
      "root = plistlib.loads(data[at:at + length])\n" +
          change +
          "xml = plistlib.dumps(root)\n"
          "koly[224:232] = struct.pack('>Q', len(xml))\n"
          "open(sys.argv[2], 'wb').write(data[:at] + xml + bytes(koly))\n",
      {platform::getAbsolutePath("source.dmg"),
       platform::getAbsolutePath(out)});
}

} // unnamed namespace

TEST("convert keeps the sectors in every format") {
  for (const char *layout : {"GPTSPUD", "NONE"}) {
    ut::Context context(layout);
    const Setup setup({"-layout", layout});
    const std::string source = sectors("source.dmg");

    for (const char *format : {"UDRO", "UDZO", "UDBZ", "ULMO"}) {
      ut::Context inner(format);
      succeed({"source.dmg", "-format", format, "-o", format, "-quiet"});
      CHECK(sectors(std::string(format) + ".dmg") == source);
      // The blocks of the image are those of the format.
      const std::string type = std::string(format) == "UDRO"   ? "raw"
                               : std::string(format) == "UDZO" ? "zlib"
                               : std::string(format) == "UDBZ" ? "bzip2"
                                                               : "xz";
      const std::string listing =
          harness::listImage(std::string(format) + ".dmg");
      CHECK_CONTAINS(listing, type);

      for (const char *other : {"zlib", "bzip2", "xz"}) {
        if (type != other)
          CHECK(listing.find(other) == std::string::npos);
      }
      // Also from the converted image.
      succeed({"-quiet", "-format", "UDZO", std::string(format) + ".dmg",
               "-o", "again", "-ov"});
      CHECK(sectors("again.dmg") == source);
    }

    // UDRW is the disk without a container, and converting it gives it back.
    succeed({"-quiet", "source.dmg", "-format", "UDRW", "-o", "raw"});
    CHECK(read("raw.dmg") == source);
    succeed({"-quiet", "raw.dmg", "-format", "UDZO", "-o", "from-raw"});
    CHECK(sectors("from-raw.dmg") == source);
  }
}

TEST("convert takes images of APFS and LZFSE images") {
  const Setup setup({"-fs", "APFS"});
  const std::string source = sectors("source.dmg");
  succeed({"-quiet", "source.dmg", "-format", "UDRW", "-o", "raw"});
  CHECK(read("raw.dmg") == source);
  succeed({"-quiet", "raw.dmg", "-format", "UDBZ", "-o", "bz"});
  CHECK(sectors("bz.dmg") == source);

  if (!compress::lzfseAvailable()) {
    CHECK_CONTAINS(failure({"source.dmg", "-format", "ULFO", "-o", "fse"}),
                   "convert failed - -format ULFO: ");
    return;
  }

  succeed({"-quiet", "source.dmg", "-format", "ULFO", "-o", "fse"});
  succeed({"-quiet", "fse.dmg", "-format", "UDRW", "-o", "fse-raw"});
  CHECK(read("fse-raw.dmg") == source);
}

TEST("convert prints the image that it made and takes the level of zlib") {
  const Setup setup;
  harness::Result result =
      convert({"source.dmg", "-format", "udzo", "-o", "Out.DMG"});
  REQUIRE(result.status == 0);
  CHECK_EQ(result.out,
           "created: " + platform::getRealPath("Out.DMG") + "\n");
  result = convert({"source.dmg", "-format", "UDZO", "-o", "a.img", "-plist",
                    "-puppetstrings", "-tasks", "1"});
  REQUIRE(result.status == 0);
  CHECK(exists("a.img.dmg"));
  CHECK_CONTAINS(result.out, "PERCENT:-1.000000\n");
  CHECK_CONTAINS(result.out, "PERCENT:100.000000\n");
  CHECK_CONTAINS(result.out, "<string>" +
                                 platform::getRealPath("a.img.dmg") +
                                 "</string>");

  succeed({"-quiet", "source.dmg", "-format", "UDZO", "-o", "zero",
           "-imagekey", "zlib-level=0"});
  CHECK_CONTAINS(harness::listImage("zero.dmg"), "types=raw name=disk");
  succeed({"-quiet", "source.dmg", "-format", "UDZO", "-o", "nine",
           "-tgtimagekey", "zlib-level=9"});
  harness::listImage("nine.dmg");
  CHECK(read("nine.dmg").size() < read("zero.dmg").size() / 4);
  result = convert({"source.dmg", "-format", "UDZO", "-o", "key", "-imagekey",
                    "ci=1", "-srcimagekey", "zlib-level=9", "-quiet"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err,
           "hdiutil: convert: warning: -imagekey ci=1 is ignored\n"
           "hdiutil: convert: warning: -srcimagekey zlib-level=9 is "
           "ignored\n");
}

TEST("convert says what is wrong with the command line") {
  const Setup setup;
  CHECK_CONTAINS(failure({"-format", "UDZO", "-o", "out"}),
                 "image name parameter missing\nUsage: ");
  CHECK_CONTAINS(failure({"source.dmg", "-o", "out"}),
                 "-format is missing\nUsage: ");
  CHECK_CONTAINS(failure({"source.dmg", "-format", "UDZO"}),
                 "-o is missing\nUsage: ");
  CHECK_CONTAINS(failure({"a", "b"}), "only one source can be given");
  CHECK_CONTAINS(failure({"a", "-format", "UDZO", "-o", "b", "-o", "c"}),
                 "only one image can be given: \"b\" and \"c\"");
  CHECK_CONTAINS(failure({"a", "-format", "UDZO", "-o", "", "-o", "c"}),
                 "hdiutil: convert: the image name is empty\nUsage: ");
  CHECK_CONTAINS(failure({"", "a", "-format", "UDZO", "-o", "c"}),
                 "the image name is empty");
  CHECK_CONTAINS(failure({"source.dmg", "-bogus"}), "unknown option");
  CHECK_CONTAINS(failure({"source.dmg", "-format", "UDTO", "-o", "out"}),
                 "convert failed - -format UDTO is not supported\n");
  CHECK_CONTAINS(failure({"source.dmg", "-format", "XXXX", "-o", "out"}),
                 "Function not implemented (-format XXXX)");
  CHECK_CONTAINS(failure({"source.dmg", "-encryption"}),
                 "-encryption is not supported");
  CHECK_CONTAINS(failure({"source.dmg", "-tasks", "0"}), "Invalid argument");
  CHECK_CONTAINS(failure({"none.dmg", "-format", "UDZO", "-o", "out"}),
                 "none.dmg: No such file or directory");
  CHECK_CONTAINS(failure({"src", "-format", "UDZO", "-o", "out"}),
                 "src: not a file");
  CHECK(!exists("out.dmg"));
}

TEST("convert replaces an image only with -ov and never its source") {
  const Setup setup;
  REQUIRE(ut::writeFile("old.dmg", "old"));
  CHECK_CONTAINS(failure({"source.dmg", "-format", "UDZO", "-o", "old"}),
                 "convert failed - File exists\n");
  CHECK_EQ(read("old.dmg"), "old");
  REQUIRE(ut::makeDirs("folder.dmg"));
  CHECK_CONTAINS(
      failure({"source.dmg", "-format", "UDZO", "-o", "folder", "-ov"}),
      "folder.dmg: Is a directory");

  // The source under its name, under another one and through a link.
  const std::string source = read("source.dmg");
  REQUIRE(link("source.dmg", "hard.dmg") == 0);
  REQUIRE(ut::makeSymlink("source.dmg", "soft.dmg"));

  for (const char *name : {"source", "source.dmg", "hard", "soft"}) {
    ut::Context context(name);
    CHECK_CONTAINS(
        failure({"source.dmg", "-format", "UDRO", "-o", name, "-ov"}),
        "is the input");
    CHECK(read("source.dmg") == source);
  }

  CHECK_CONTAINS(failure({"source.dmg", "-format", "UDRO", "-o", "hard"}),
                 "File exists");
  succeed({"-quiet", "source.dmg", "-format", "UDRO", "-o", "old", "-ov"});
  CHECK(sectors("old.dmg") == sectors("source.dmg"));
  CHECK(!hasTemporary("."));
}

TEST("convert checks the checksums of the source first") {
  const Setup setup;
  REQUIRE(ut::writeFile("old.dmg", "old"));
  std::string image = read("source.dmg");
  image[image.size() - 512 + 352 + 8] ^= 1; // the master checksum
  REQUIRE(ut::writeFile("master.dmg", image));
  CHECK_CONTAINS(
      failure({"master.dmg", "-format", "UDZO", "-o", "old", "-ov"}),
      "convert failed - master.dmg: checksum is INVALID\n");
  image = read("source.dmg");
  image[10] ^= 1; // in a compressed block
  REQUIRE(ut::writeFile("block.dmg", image));
  CHECK_CONTAINS(
      failure({"block.dmg", "-format", "UDZO", "-o", "old", "-ov"}),
      "block.dmg: checksum is INVALID (");
  CHECK_EQ(read("old.dmg"), "old");
  CHECK(!hasTemporary("."));

  // No checksums at all, and only some.
  edit("none.dmg", "koly[352:356] = bytes(4)\n"
                   "for e in root['resource-fork']['blkx']:\n"
                   "    e['Data'] = e['Data'][:64] + bytes(4) + "
                   "e['Data'][68:]\n");
  harness::Result result =
      convert({"none.dmg", "-format", "UDZO", "-o", "out", "-quiet"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "hdiutil: convert: warning: none.dmg: the image has no "
                       "checksum\n");
  CHECK(sectors("out.dmg") == sectors("source.dmg"));
  edit("some.dmg", "koly[352:356] = bytes(4)\n"
                   "e = root['resource-fork']['blkx'][0]\n"
                   "e['Data'] = e['Data'][:64] + bytes(4) + e['Data'][68:]\n");
  result = convert({"some.dmg", "-format", "UDZO", "-o", "out2", "-quiet"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "not all of the image has a checksum");
  edit("md5.dmg", "koly[352:356] = struct.pack('>I', 4)\n");
  CHECK_CONTAINS(failure({"md5.dmg", "-format", "UDZO", "-o", "out3"}),
                 "md5.dmg: the checksum type 4 is not supported");
  CHECK(!exists("out3.dmg"));
}

// verify and convert refuse the same images.
TEST("verify and convert refuse a wrong trailer, checksum or property list") {
  const Setup setup;
  const struct {
    const char *change;
    const char *message;
  } cases[] = {
      {"koly[4:8] = struct.pack('>I', 5)\n", "unsupported UDIF trailer"},
      {"koly[8:12] = struct.pack('>I', 508)\n", "unsupported UDIF trailer"},
      {"koly[356:360] = bytes(4)\n", "a CRC-32 of 0 bits is not supported"},
      {"e = root['resource-fork']['blkx'][0]\n"
       "e['Data'] = e['Data'][:68] + bytes(4) + e['Data'][72:]\n",
       "a CRC-32 of 0 bits is not supported"},
      {"koly[60:64] = struct.pack('>I', 2)\n", "segment"},
      {"koly[492:500] = struct.pack('>Q', "
       "struct.unpack('>Q', koly[492:500])[0] + 1)\n",
       "the number of sectors"},
  };

  for (const auto &test : cases) {
    ut::Context context(test.change);
    edit("bad.dmg", test.change);
    const harness::Result verified =
        harness::runTool({"verify", "bad.dmg"});
    CHECK_EQ(verified.status, 1);
    CHECK_CONTAINS(verified.err, test.message);
    CHECK(verified.out.find("VALID") == std::string::npos);
    CHECK_CONTAINS(failure({"bad.dmg", "-format", "UDZO", "-o", "out"}),
                   test.message);
  }

  // A binary property list at the place of the XML.
  harness::runPython(
      "import plistlib, struct, sys\n"
      "data = open(sys.argv[1], 'rb').read()\n"
      "koly = bytearray(data[-512:])\n"
      "at, length = struct.unpack('>QQ', koly[216:232])\n"
      "root = plistlib.loads(data[at:at + length])\n"
      "xml = plistlib.dumps(root, fmt=plistlib.FMT_BINARY)\n"
      "koly[224:232] = struct.pack('>Q', len(xml))\n"
      "open(sys.argv[2], 'wb').write(data[:at] + xml + bytes(koly))\n",
      {platform::getAbsolutePath("source.dmg"),
       platform::getAbsolutePath("binary.dmg")});
  CHECK_CONTAINS(harness::runTool({"verify", "binary.dmg"}).err,
                 "invalid UDIF property list");
  CHECK_CONTAINS(failure({"binary.dmg", "-format", "UDZO", "-o", "out"}),
                 "invalid UDIF property list");
  CHECK(!exists("out.dmg"));
}

TEST("convert drops a signature and other resources with a warning") {
  const Setup setup;
  // Where codesign records its signature; the bytes do not matter here.
  edit("signed.dmg", "koly[296:312] = struct.pack('>QQ', 0, 64)\n"
                     "root['resource-fork']['LPic'] = []\n");
  const harness::Result result =
      convert({"signed.dmg", "-format", "UDZO", "-o", "out", "-quiet"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err,
           "hdiutil: convert: warning: signed.dmg: the signature is not kept; "
           "sign the new image\n"
           "hdiutil: convert: warning: signed.dmg: the resources of the image "
           "are not kept (LPic), such as a licence to accept\n");
  const std::string image = read("out.dmg");
  const uint8_t *koly =
      reinterpret_cast<const uint8_t *>(image.data() + image.size() - 512);
  CHECK_EQ(udif::getSignatureOffset(koly), 0u);
  CHECK_EQ(udif::getSignatureLength(koly), 0u);
}

TEST("convert escapes what the warnings take from an image") {
  const Setup setup;
  edit("named.dmg", "root['resource-fork']['a\\n\\x7f\\x85'] = []\n");
  const harness::Result result =
      convert({"named.dmg", "-format", "UDZO", "-o", "out", "-quiet"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "(a\\x0a\\x7f\\xc2\\x85)");
}

TEST("convert never takes a damaged or unsupported image as a raw disk") {
  const Setup setup({"-format", "UDRO"});
  const std::string image = read("source.dmg");
  const std::string force = "diskimage-class=CRawDiskImage";
  const std::vector<std::string> to = {"-format", "UDZO", "-o", "out"};
  const auto from = [&](const std::string &name, bool forced) {
    std::vector<std::string> args = {name};
    args.insert(args.end(), to.begin(), to.end());

    if (forced) {
      args.push_back("-srcimagekey");
      args.push_back(force);
    }

    return failure(args);
  };

  // Cut off: it starts like a raw disk with a partition map.
  REQUIRE(ut::writeFile("cut.dmg",
                        image.substr(0, (image.size() - 512) / 512 * 512)));
  for (bool forced : {false, true}) {
    const std::string refused = from("cut.dmg", forced);
    CHECK_CONTAINS(refused, "(it looks like a damaged UDIF image)\n");
  }

  // Cut before the list: only the partition map tells, so force takes it.
  uint8_t trailer[udif::TrailerSize];
  memcpy(trailer, image.data() + image.size() - sizeof(trailer),
         sizeof(trailer));
  const size_t list = static_cast<size_t>(udif::getXmlOffset(trailer));
  REQUIRE(ut::writeFile("short.dmg", image.substr(0, list / 2 / 512 * 512)));
  const std::string shorter = from("short.dmg", false);
  CHECK_CONTAINS(shorter, "partition table");
  CHECK_CONTAINS(shorter, "); -srcimagekey " + force);

  std::string damaged = image;
  damaged[damaged.size() - 512 + 216] = 0x7f; // the place of the list
  REQUIRE(ut::writeFile("list.dmg", damaged));
  CHECK_CONTAINS(from("list.dmg", false), "image not recognized (");
  CHECK_CONTAINS(from("list.dmg", true), "a UDIF image is not a raw disk");

  REQUIRE(ut::writeFile("secret.dmg", "encrcdsa" + std::string(4088, 'x')));
  CHECK_CONTAINS(from("secret.dmg", true), "encrypted images are not");
  REQUIRE(ut::writeFile("sparse.dmg", "sprs" + std::string(4092, 'x')));
  CHECK_CONTAINS(from("sparse.dmg", true), "sparse images are not");
  damaged = image;
  damaged[damaged.size() - 512 + 63] = 2; // the segment count
  REQUIRE(ut::writeFile("segment.dmg", damaged));
  CHECK_CONTAINS(from("segment.dmg", true), "segmented images are not");

  REQUIRE(ut::writeFile("data.bin", std::string(65536, 'd')));
  CHECK_CONTAINS(from("data.bin", false), "no partition map, HFS+ volume");
  CHECK(!exists("out.dmg"));
  CHECK(!hasTemporary("."));
  succeed({"-quiet", "data.bin", "-format", "UDZO", "-o", "out",
           "-imagekey", force});
  CHECK(sectors("out.dmg") == std::string(65536, 'd'));
}

TEST("convert refuses an image that does not describe all of its sectors") {
  const Setup setup;
  // The trailer says more sectors than the tables.
  std::string image = read("source.dmg");
  image[image.size() - 512 + 494] = 1;
  // Wrong stored data too: the tables are checked first.
  image[0] ^= 1;
  REQUIRE(ut::writeFile("more.dmg", image));
  CHECK_CONTAINS(failure({"more.dmg", "-format", "UDRW", "-o", "out"}),
                 "the number of sectors does not match the block tables");

  // A table without blocks, and no checksum that would tell.
  edit("hole.dmg",
       "def change(table):\n"
       "    table = bytearray(table)\n"
       "    table[64:136] = bytes(72)\n"
       "    return table\n"
       "for entry in root['resource-fork']['blkx']:\n"
       "    entry['Data'] = bytes(change(entry['Data']))\n"
       "table = bytearray(root['resource-fork']['blkx'][0]['Data'])\n"
       "table[200:204] = bytes(4)\n"
       "root['resource-fork']['blkx'][0]['Data'] = bytes(table[:204])\n"
       "koly[80:216] = bytes(136)\n"
       "koly[352:488] = bytes(136)\n");
  CHECK_CONTAINS(failure({"hole.dmg", "-format", "UDZO", "-o", "out"}),
                 "a block table does not describe all of its sectors");
  CHECK(!exists("out.dmg"));
  CHECK(!hasTemporary("."));
}

TEST("convert takes back an HFS+ volume that ends inside a block") {
  harness::requirePython();
  REQUIRE(chdir(ut::tmpDir().c_str()) == 0);
  REQUIRE(harness::runTool({"create", "-quiet", "-ov", "-layout", "NONE",
                            "-fs", "HFS+", "-size", "8193b", "blank.dmg"})
              .status == 0);
  succeed({"-quiet", "blank.dmg", "-format", "UDZO", "-o", "packed.dmg",
           "-ov"});
  CHECK(sectors("packed.dmg") == read("blank.dmg"));
}
