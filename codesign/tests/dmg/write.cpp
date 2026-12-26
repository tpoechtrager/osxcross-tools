/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "dmg/write.h"

#include <sys/stat.h>

#include <unistd.h>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/codesign/signature/embedded.h"
#include "common/base/util/file.h"
#include "harness/encrypted-image.h"
#include "harness/program.h"
#include "sign/dmg.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string read(const std::string &path) {
  std::string data;
  REQUIRE(ut::readFile(path, data));
  return data;
}

// What signing 'image' with these options gives, computed in memory.
std::string signedImage(const std::string &image, const std::string &identifier,
                        bool force = false) {
  util::Bytes data = util::toBytes(image);
  sign::Options options;
  options.identifier = identifier;
  options.force = force;
  std::string error;
  REQUIRE(sign::signDiskImage(data, "x.dmg", options, error));
  return util::toString(data);
}

// Signs the image at 'path' as signedImage() does, but in the file.
bool writeImage(const std::string &path, const std::string &identifier,
                std::string &error,
                const std::function<bool(int)> &onStep =
                    std::function<bool(int)>()) {
  dmg::FileSource source;
  dmg::Image image;
  sign::Options options;
  options.identifier = identifier;
  options.force = true;
  util::Bytes signature;
  REQUIRE(source.open(path));
  REQUIRE(dmg::parseImage(source, image, error));
  REQUIRE(sign::makeDiskImageSignature(source, image, "x.dmg", options,
                                       signature, error));
  return dmg::writeSignature(path, source, image, signature, error, onStep);
}

struct Images {
  Images()
      : path(ut::tmpDir() + "/x.dmg"), plain(read(harness::copyDiskImage(
                                           "small.dmg", "plain.dmg"))),
        old(signedImage(plain, "old")),
        expected(signedImage(old, "a.new.identifier", /*force=*/true)) {
    REQUIRE(ut::writeFile(path, old));
  }

  std::string path, plain, old, expected;
};

platform::FileInfo getInfo(const std::string &path) {
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(path, false, info));
  return info;
}

} // unnamed namespace

TEST("a signature is written into the file of the image") {
  const Images images;
  const platform::FileInfo before = getInfo(images.path);
  std::string error;
  REQUIRE(writeImage(images.path, "a.new.identifier", error));
  CHECK_EQ(read(images.path), images.expected);
  CHECK_EQ(getInfo(images.path).file, before.file);
}

TEST("the image is not destroyed at any step of writing") {
  const Images images;
  // The signature and the trailer are longer or shorter than the old ones.
  for (const char *identifier :
       {"a", "a.new.identifier.that.is.longer.than.the.old.one"}) {
    ut::Context context(identifier);
    const std::string expected =
        signedImage(images.old, identifier, /*force=*/true);
    REQUIRE(ut::writeFile(images.path, images.old));
    std::vector<std::string> states;
    std::string error;
    REQUIRE(writeImage(images.path, identifier, error, [&](int) {
      states.push_back(read(images.path));
      return true;
    }));
    REQUIRE(states.size() == 5u);
    CHECK_EQ(states.back(), expected);

    // What a process that is killed after a step leaves: an image that can
    // be signed, with the same result.
    for (size_t i = 0; i + 1 < states.size(); ++i) {
      ut::Context step("after step " + std::to_string(i + 1));
      util::Bytes bytes = util::toBytes(states[i]);
      dmg::Image image;
      REQUIRE(dmg::parseImage(bytes, image, error));
      CHECK_EQ(image.signatureSize, 0u);
      CHECK_EQ(signedImage(states[i], identifier), expected);

      // Apple's codesign on macOS 27 refuses a signature length of 0 with
      // the magic of a signature behind the data. Only the states between
      // two calls may have it.
      if (i == 1 || i == 2)
        CHECK(util::readBE32(bytes.data() + image.dataEnd) != 0xfade0cc0u);
    }
  }
}

TEST("an error while writing restores the image") {
  const Images images;

  for (int failing = 1; failing <= 5; ++failing) {
    ut::Context context("step " + std::to_string(failing));
    std::string error;
    CHECK(!writeImage(images.path, "a.new.identifier", error,
                      [&](int step) { return step != failing; }));
    CHECK_EQ(error, "stopped");
    CHECK_EQ(read(images.path), images.old);
  }
}

TEST("an image that may not be changed in place is replaced") {
  const Images images;
  std::string error;

  // Another name keeps the old image.
  const std::string other = ut::tmpDir() + "/other.dmg";
  REQUIRE(!link(images.path.c_str(), other.c_str()));
  REQUIRE(writeImage(images.path, "a.new.identifier", error));
  CHECK_EQ(read(images.path), images.expected);
  CHECK_EQ(read(other), images.old);

  // A file that cannot be opened for writing. Root can open it.
  if (getuid()) {
    REQUIRE(ut::writeFile(other, images.old));
    REQUIRE(!chmod(other.c_str(), 0444));
    const uint64_t file = getInfo(other).file;
    REQUIRE(writeImage(other, "a.new.identifier", error));
    CHECK_EQ(read(other), images.expected);
    CHECK(getInfo(other).file != file);
    CHECK_EQ(getInfo(other).mode, 0444u);
  }
}

TEST("a signature is written through a symbolic link") {
  const Images images;
  const std::string link = ut::tmpDir() + "/link.dmg";
  REQUIRE(ut::makeSymlink(images.path, link));
  std::string error;
  REQUIRE(writeImage(link, "a.new.identifier", error));
  CHECK_EQ(read(images.path), images.expected);
  CHECK_EQ(getInfo(link).type, platform::FILE_SYMLINK);
}

namespace {

// An encrypted image with two key blobs, unsigned ('plain'), signed
// ('old') and signed again ('expected').
struct EncryptedImages {
  explicit EncryptedImages(size_t headerSize = 4096)
      : path(ut::tmpDir() + "/x.dmg"),
        plain(util::toString(harness::makeEncryptedImage(
            5000, headerSize, {{2, 56}, {1, 40}}))),
        old(signedImage(plain, "old")),
        expected(signedImage(old, "a.new.identifier", /*force=*/true)) {
    REQUIRE(ut::writeFile(path, old));
  }

  std::string path, plain, old, expected;
};

std::string getIdentifier(const std::string &content) {
  const util::Bytes data = util::toBytes(content);
  dmg::Image image;
  signature::EmbeddedSignature embedded;
  std::string error;
  REQUIRE(dmg::parseImage(data, image, error));

  if (!image.signatureSize)
    return std::string();

  REQUIRE(dmg::readDiskImageSignature(data, image, embedded, error));
  return embedded.getPrimary().identifier;
}

void checkContents(const std::string &state, const std::string &plain) {
  CHECK(harness::getKeyBlobs(util::toBytes(state)) ==
        harness::getKeyBlobs(util::toBytes(plain)));
  CHECK(harness::getEncryptedData(util::toBytes(state)) ==
        harness::getEncryptedData(util::toBytes(plain)));
}

} // unnamed namespace

TEST("a signature is written into the header of an encrypted image") {
  const EncryptedImages images;
  const platform::FileInfo before = getInfo(images.path);
  std::string error;
  REQUIRE(writeImage(images.path, "a.new.identifier", error));
  CHECK_EQ(read(images.path), images.expected);
  CHECK_EQ(images.expected.size(), images.plain.size());
  CHECK_EQ(getInfo(images.path).file, before.file);
  checkContents(images.expected, images.plain);
}

TEST("an encrypted image is not destroyed at any step of writing") {
  const EncryptedImages images;

  // The first signature makes the table longer and moves the key blobs.
  for (const std::string *start : {&images.plain, &images.old}) {
    ut::Context context(start == &images.plain ? "unsigned" : "signed");
    const std::string expected =
        signedImage(*start, "a.new.identifier", /*force=*/true);
    REQUIRE(ut::writeFile(images.path, *start));
    std::vector<std::string> states;
    std::string error;
    REQUIRE(writeImage(images.path, "a.new.identifier", error, [&](int) {
      states.push_back(read(images.path));
      return true;
    }));
    REQUIRE(states.size() == 5u);
    CHECK_EQ(states.back(), expected);

    // What a process that is killed after a step leaves: the old signature
    // or the new one, with all key blobs, and an image that can be signed.
    for (size_t i = 0; i < states.size(); ++i) {
      ut::Context step("after step " + std::to_string(i + 1));
      CHECK_EQ(getIdentifier(states[i]),
               i ? "a.new.identifier" : getIdentifier(*start));
      checkContents(states[i], images.plain);
      CHECK_EQ(signedImage(states[i], "a.new.identifier", /*force=*/true),
               expected);
    }
  }
}

TEST("an error while writing leaves an encrypted image usable") {
  const EncryptedImages images;

  for (int failing = 1; failing <= 5; ++failing) {
    ut::Context context("step " + std::to_string(failing));
    REQUIRE(ut::writeFile(images.path, images.old));
    std::string error;
    CHECK(!writeImage(images.path, "a.new.identifier", error,
                      [&](int step) { return step != failing; }));
    CHECK_EQ(error, "stopped");
    checkContents(read(images.path), images.plain);
    CHECK_EQ(getIdentifier(read(images.path)),
             failing > 1 ? "a.new.identifier" : "old");
  }
}

TEST("an encrypted image without room for a copy of the header is replaced") {
  // Room for the signature, but not for a second copy of it.
  const EncryptedImages images(700);
  const uint64_t file = getInfo(images.path).file;
  std::string error;
  int steps = 0;
  REQUIRE(writeImage(images.path, "a.new.identifier", error, [&](int) {
    ++steps;
    return true;
  }));
  CHECK_EQ(steps, 0);
  CHECK_EQ(read(images.path), images.expected);
  CHECK(getInfo(images.path).file != file);
}

TEST("an encrypted image with two names is replaced") {
  const EncryptedImages images;
  const std::string other = ut::tmpDir() + "/other.dmg";
  REQUIRE(!link(images.path.c_str(), other.c_str()));
  std::string error;
  REQUIRE(writeImage(images.path, "a.new.identifier", error));
  CHECK_EQ(read(images.path), images.expected);
  CHECK_EQ(read(other), images.old);
}
