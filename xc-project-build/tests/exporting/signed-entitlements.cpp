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

void appendBE32(std::string &out, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8)
    out += static_cast<char>(value >> shift);
}

// A universal file of two thin ones.
std::string combine(const std::string &arm, const std::string &intel) {
  const uint32_t first = 0x4000;
  const uint32_t second =
      first + static_cast<uint32_t>((arm.size() + 0x3fff) & ~size_t(0x3fff));
  std::string out;
  appendBE32(out, macho::MagicFat);
  appendBE32(out, 2);

  for (uint32_t value : {0x0100000cu, 0u, first,
                         static_cast<uint32_t>(arm.size()), 14u, 0x01000007u,
                         3u, second, static_cast<uint32_t>(intel.size()), 14u})
    appendBE32(out, value);

  out.resize(first);
  out += arm;
  out.resize(second);
  out += intel;
  return out;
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
  CHECK(readEntitlements(combine(arm, sign("x86_64-exe", "one")), error));
  CHECK(!readEntitlements(combine(arm, sign("x86_64-exe", "two")), error));
  CHECK_CONTAINS(error, "of the architectures differ");
}
