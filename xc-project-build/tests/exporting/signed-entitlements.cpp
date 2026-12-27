/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

// The entitlements of signatures of the codesign of this repository.

#include <string>
#include <vector>

#include "common/base/macho/macho.h"
#include "common/base/util/bytes.h"
#include "common/tests/harness/macho-fixtures.h"
#include "harness/archive.h"
#include "exporting/codesign.h"
#include "exporting/signed-entitlements.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Signs a copy of a fixture ad hoc with the value of one key and returns it.
std::string sign(const std::string &machO, const std::string &value) {
  const std::string dir = ut::tmpDir() + "/" + machO + value;
  REQUIRE(ut::makeDirs(dir));
  const util::Bytes data = harness::readMachO(machO);
  const std::string file = dir + "/code";
  REQUIRE(ut::writeFile(file, std::string(data.begin(), data.end()), 0755));
  REQUIRE(ut::writeFile(dir + "/e.xcent",
                        "<plist version=\"1.0\"><dict><key>org.example.key"
                        "</key><string>" +
                            value + "</string></dict></plist>\n"));
  exporting::Codesign codesign(UT_CODESIGN, dir);
  std::string error;
  REQUIRE(codesign.run({"--sign", "-", "--entitlements", dir + "/e.xcent",
                        "--generate-entitlement-der", file},
                       error));
  std::string signedCode;
  REQUIRE(ut::readFile(file, signedCode));
  return signedCode;
}

bool readEntitlements(const std::string &data, std::string &error) {
  const std::string file = ut::tmpDir() + "/subject";
  REQUIRE(ut::writeFile(file, data, 0755));
  plist::Value value;
  return exporting::readSignedEntitlements(file, value, error);
}

} // unnamed namespace

TEST("the XML and the DER entitlements must agree") {
  std::string data = sign("arm64-exe", "one");
  std::string error;
  CHECK(readEntitlements(data, error));
  const size_t at = data.find("<string>one</string>");
  REQUIRE(at != std::string::npos);
  data.replace(at + 8, 3, "two");
  CHECK(!readEntitlements(data, error));
  CHECK_CONTAINS(error, "XML and the DER entitlements differ");
}

TEST("all architectures must have the same entitlements") {
  const std::string arm = sign("arm64-exe", "one");
  std::string error;
  const std::string same = sign("x86_64-exe", "one");
  const std::string other = sign("x86_64-exe", "two");
  CHECK(readEntitlements(harness::combine(arm, same), error));
  CHECK(!readEntitlements(harness::combine(arm, other), error));
  CHECK_CONTAINS(error, "of the architectures differ");
}

TEST("integers are compared by their number") {
  plist::Value xml = plist::makeInteger(16), der = plist::makeInteger(16);
  xml.string = "0x10";
  CHECK(exporting::isSameValue(xml, der));
  xml.string = "+016";
  CHECK(exporting::isSameValue(xml, der));
  xml.string = "-16";
  CHECK(!exporting::isSameValue(xml, der));
}
