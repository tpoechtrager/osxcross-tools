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

// Files that ld64.lld linked and signed: the checker accepts the linker's
// signature, and codesign replaces it without --force.

#include "sign/macho.h"

#include "framework/files.h"
#include "framework/test.h"
#include "harness/csverify.h"
#include "harness/linker.h"

namespace {

util::Bytes readFile(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return util::toBytes(content);
}

} // unnamed namespace

TEST("the signature of ld64.lld is replaced without force") {
  const std::string path =
      harness::linkMachO("tool", {"-target", "arm64-apple-macos11"});
  const harness::SignatureCheck linker = harness::checkSignature(path);
  CHECK_EQ(linker.errors, "");
  CHECK_EQ(linker.get("0.cd0.flags"), std::to_string(0x20002));
  CHECK_EQ(linker.get("0.cd0.identifier"), "tool");

  util::Bytes data = readFile(path);
  std::string error;
  REQUIRE(sign::signMachO(data, "tool", sign::Options(), error));
  REQUIRE(ut::writeFile(path, util::toString(data), 0755));

  const harness::SignatureCheck check = harness::checkSignature(path);
  CHECK_EQ(check.errors, "");
  CHECK_EQ(check.get("0.cd0.flags"), "2");
  CHECK_EQ(check.get("0.cd0.page_size"), "16384");
  CHECK_EQ(check.get("0.slots"), "0,2,65536");
  CHECK_EQ(check.get("0.dataoff"), linker.get("0.dataoff"));
}

TEST("files of ld64.lld for several architectures and types") {
  struct Case {
    const char *name;
    std::vector<std::string> args;
  };

  const Case cases[] = {
      {"x86_64", {"-target", "x86_64-apple-macos10.9"}},
      {"arm64e", {"-target", "arm64e-apple-macos11"}},
      {"ios", {"-target", "arm64-apple-ios14"}},
      {"dylib", {"-target", "arm64-apple-macos11", "-shared"}},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    const std::string path = harness::linkMachO(c.name, c.args);
    util::Bytes data = readFile(path);
    std::string error;
    REQUIRE(sign::signMachO(data, c.name, sign::Options(), error));
    REQUIRE(ut::writeFile(path, util::toString(data), 0755));

    const harness::SignatureCheck check = harness::checkSignature(path);
    CHECK_EQ(check.errors, "");
    CHECK_EQ(check.get("0.cd0.flags"), "2");
  }
}
