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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/dmg-signature.h"

#include "common/base/util/bytes.h"
#include "common/formats/image/hfsplus.h"
#include "test-framework/test.h"

namespace {

using image::HfsEntry;

const std::string Contents = "Xcode.app/Contents/";
const std::string Include =
    "Developer/Platforms/MacOSX.platform/Developer/SDKs/"
    "MacOSX10.10.sdk/usr/include/";
const std::string Header = Include + "sample.h";
const std::string Link = Include + "alias.h";

HfsEntry entry(const std::string &path, HfsEntry::Type type) {
  HfsEntry result;
  result.path = Contents + path;
  result.type = type;
  result.size = 3;
  return result;
}

std::string digest(const std::string &hex) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(hex, bytes));
  return util::toString(bytes);
}

} // unnamed namespace

TEST("an SDK file must match its SHA-1 or SHA-256 resource seal") {
  // The SHA-1 and SHA-256 of "abc" (RFC 3174 and RFC 6234).
  for (const char *hex :
       {"a9993e364706816aba3e25717850c26c9cd0d89d",
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"}) {
    ut::Context context(hex);
    extract::DmgSeal seal;
    seal.seals[Header].digest = digest(hex);
    std::string error;
    REQUIRE(seal.observe(entry(Header, HfsEntry::FILE), error));
    REQUIRE(seal.complete(error));
    CHECK(seal.checkFile(Contents + Header, util::toBytes("abc"), error));
    CHECK(!seal.checkFile(Contents + Header, util::toBytes("abd"), error));
    CHECK(!error.empty());
    CHECK(!seal.checkFile(Contents + Link, util::toBytes("abc"), error));
    CHECK(!seal.observe(entry(Header, HfsEntry::FILE), error));
  }
}

TEST("every SDK symlink must be present and match its literal target") {
  extract::DmgSeal seal;
  seal.seals[Link].symlink = true;
  seal.seals[Link].target = "sample.h";
  std::string error;
  CHECK(!seal.complete(error));
  CHECK(!error.empty());
  REQUIRE(seal.observe(entry(Link, HfsEntry::SYMLINK), error));
  CHECK(seal.complete(error));
  CHECK(seal.checkLink(Contents + Link, "sample.h", error));
  CHECK(!seal.checkLink(Contents + Link, "./sample.h", error));
  CHECK(!seal.checkLink(Contents + Link, "other.h", error));
  CHECK(!seal.checkLink(Contents + Header, "sample.h", error));
}

TEST("the SDK seal rejects extra files, nested code and type changes") {
  std::string error;
  extract::DmgSeal extra;
  CHECK(!extra.observe(entry(Header, HfsEntry::FILE), error));
  CHECK(!error.empty());

  extract::DmgSeal nested;
  nested.seals[Header] = signature::ResourceSeal();
  CHECK(!nested.observe(entry(Header, HfsEntry::FILE), error));

  extract::DmgSeal link;
  link.seals[Link].symlink = true;
  link.seals[Link].target = "sample.h";
  CHECK(!link.observe(entry(Link, HfsEntry::FILE), error));

  extract::DmgSeal file;
  file.seals[Header].digest =
      digest("a9993e364706816aba3e25717850c26c9cd0d89d");
  CHECK(!file.observe(entry(Header, HfsEntry::SYMLINK), error));
}
