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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "detect/detect.h"

#include "common/formats/archive/source.h"
#include "harness/run.h"
#include "test-framework/test.h"

namespace {

detect::Format detectCase(const std::string &name) {
  const std::string bytes = harness::readData(name + ".in");
  archive::MemorySource source(
      reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
  return detect::detectFormat(source);
}

} // unnamed namespace

TEST("every format is detected") {
  struct Row {
    const char *name;
    detect::Format format;
  };
  const Row rows[] = {{"xar", detect::XAR},
                      {"xip", detect::XIP},
                      {"xip-one-chunk", detect::XIP},
                      {"xip-bad-chunk", detect::XIP},
                      {"xip-bad-sha1", detect::XIP},
                      {"xar-signed", detect::XAR},
                      {"pbzx", detect::PBZX},
                      {"aea", detect::AEA},
                      {"aar", detect::AAR},
                      {"cpio-odc", detect::CPIO},
                      {"cpio-crc", detect::CPIO},
                      {"cpio-newc", detect::CPIO},
                      {"gzip", detect::GZIP},
                      {"gzip-cpio", detect::GZIP_CPIO},
                      {"macbinary", detect::MACBINARY},
                      {"udif", detect::UDIF},
                      {"udif-full", detect::UDIF},
                      {"udif-lzma", detect::UDIF},
                      {"xz", detect::XZ},
                      {"bzip2", detect::BZIP2},
                      {"xz-multi", detect::XZ},
                      {"bzip2-multi", detect::BZIP2},
                      {"xz-cpio", detect::XZ_CPIO},
                      {"xz-cpio-odc", detect::XZ_CPIO},
                      {"bzip2-cpio", detect::BZIP2_CPIO},
                      {"apfs-raw", detect::APFS},
                      {"apfs-sealed", detect::APFS},
                      {"apfs-magic", detect::APFS},
                      {"udif-apfs", detect::UDIF},
                      {"pkg-flat", detect::PKG},
                      {"pkg-product", detect::PKG},
                      {"pkg-opaque", detect::PKG},
                      {"pkg-cut-payload", detect::PKG},
                      {"xz-bad-data", detect::XZ},
                      {"bzip2-cut", detect::BZIP2}};

  for (const Row &row : rows) {
    ut::Context context(row.name);
    CHECK_EQ(detectCase(row.name), row.format);
  }
}

TEST("damaged files are still detected as their format") {
  CHECK_EQ(detectCase("xar-cut"), detect::XAR);
  CHECK_EQ(detectCase("cpio-newc-cut"), detect::CPIO);
  CHECK_EQ(detectCase("pbzx-cut"), detect::PBZX);
  CHECK_EQ(detectCase("gzip-bad-crc"), detect::GZIP);
  CHECK_EQ(detectCase("aea-bad-segment"), detect::AEA);
}

TEST("files of no known format are not detected") {
  CHECK_EQ(detectCase("unknown"), detect::UNKNOWN_FORMAT);
  CHECK_EQ(detectCase("empty"), detect::UNKNOWN_FORMAT);
  CHECK_EQ(detectCase("short"), detect::UNKNOWN_FORMAT);
}

TEST("a raw disk is detected by its partition table or volume header") {
  // The disk of the "udif" image, without the trailer of an image.
  CHECK_EQ(detectCase("udif-disk"), detect::DISK);

  const auto detectBytes = [](size_t offset, const std::string &magic) {
    std::string bytes(8192, '\0');
    bytes.replace(offset, magic.size(), magic);
    archive::MemorySource source(
        reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
    return detect::detectFormat(source);
  };

  CHECK_EQ(detectBytes(512, "EFI PART"), detect::DISK);
  CHECK_EQ(detectBytes(4096, "EFI PART"), detect::DISK);
  CHECK_EQ(detectBytes(512, std::string("PM\0\0", 4)), detect::DISK);
  CHECK_EQ(detectBytes(1024, std::string("H+\0\4", 4)), detect::DISK);
  CHECK_EQ(detectBytes(1024, std::string("HX\0\5", 4)), detect::DISK);
  CHECK_EQ(detectBytes(1024, "H+"), detect::UNKNOWN_FORMAT);
  // An MBR alone does not say what is on the disk.
  CHECK_EQ(detectBytes(510, "\x55\xaa"), detect::UNKNOWN_FORMAT);
  CHECK_EQ(detectBytes(450, std::string("\xaf") + std::string(59, '\0') +
                                "\x55\xaa"),
           detect::DISK);
}

TEST("the magic number of APFS does not take files from other formats") {
  // "NXSB" at offset 32 without a superblock behind it.
  std::string bytes = harness::readData("gzip.in");
  REQUIRE(bytes.size() > 36);
  bytes.replace(32, 4, "NXSB");
  archive::MemorySource gzip(
      reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
  CHECK_EQ(detect::detectFormat(gzip), detect::GZIP);
}

TEST("a disk image whose data starts like a gzip file is a disk image") {
  // The first bytes of a data fork are compressed data. The detection looks
  // at the trailer first.
  std::string bytes = harness::readData("udif.in");
  bytes[0] = '\x1f';
  bytes[1] = '\x8b';
  archive::MemorySource source(
      reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
  CHECK_EQ(detect::detectFormat(source), detect::UDIF);
}

TEST("a MacBinary file whose data fork ends with the trailer is MacBinary") {
  // No resource fork and a data fork that is a multiple of 128 bytes: the
  // file ends with the trailer of the disk image.
  const std::string bytes = harness::readData("macbinary.in");
  CHECK_EQ(detectCase("macbinary"), detect::MACBINARY);
  CHECK_EQ(bytes.size() % 128, 0u);
}

TEST("the names of the formats round trip") {
  for (int i = detect::XAR; i <= detect::DISK; i++) {
    detect::Format parsed = detect::UNKNOWN_FORMAT;
    const detect::Format format = static_cast<detect::Format>(i);
    REQUIRE(detect::parseFormatName(detect::formatName(format), parsed));
    CHECK_EQ(parsed, format);
  }

  detect::Format ignored;
  CHECK(!detect::parseFormatName("tar", ignored));
  CHECK(!detect::parseFormatName("unknown", ignored));
}
