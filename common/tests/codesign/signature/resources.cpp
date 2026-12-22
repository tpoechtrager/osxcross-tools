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

#include "common/codesign/signature/resources.h"

#include "test-framework/test.h"

namespace {

const std::string Sha1 = "<data>AAECAwQFBgcICQoLDA0ODxAREhM=</data>";
const std::string Sha256 =
    "<data>AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8=</data>";
const std::string Link = "<key>symlink</key><string>../A&amp;B</string>";

util::Bytes resources(const std::string &entries) {
  return util::toBytes("<dict><key>files2</key><dict>" + entries +
                       "</dict></dict>");
}

} // unnamed namespace

TEST("resource seals preserve paths and targets and prefer SHA-256") {
  const util::Bytes data = resources(
      "<key>SDK/a</key>" + Sha1 +
      "<key>SDK/b</key><dict><key>hash2</key>" + Sha256 +
      "<key>hash</key>" + Sha1 +
      "<key>optional</key><true/></dict>"
      "<key>SDK/c</key><dict>" + Link + "</dict>"
      "<key>Framework</key><dict><key>cdhash</key>" + Sha1 +
      "<key>requirement</key><string>anchor apple</string></dict>");
  signature::ResourceSeals seals;
  std::string error;
  REQUIRE(signature::parseResourceSeals(data, seals, error));
  CHECK_EQ(seals.size(), 4u);
  std::string bytes;

  for (char i = 0; i < 32; ++i)
    bytes += i;

  CHECK_EQ(seals["SDK/a"].digest, bytes.substr(0, 20));
  CHECK_EQ(seals["SDK/b"].digest, bytes);
  CHECK(seals["SDK/c"].symlink);
  CHECK_EQ(seals["SDK/c"].target, "../A&B");
  CHECK(seals.count("Framework") == 1);
  CHECK(!seals["Framework"].symlink);
  CHECK(seals["Framework"].digest.empty());
}

TEST("resource seals reject missing, duplicate and ambiguous entries") {
  signature::ResourceSeals seals;
  std::string error;
  auto reject = [&](const util::Bytes &data) {
    CHECK(!signature::parseResourceSeals(data, seals, error));
    CHECK(!error.empty());
    CHECK(seals.empty());
  };

  reject(util::toBytes("<dict><key>files</key><dict/></dict>"));
  CHECK_CONTAINS(error, "SDKs are not sealed");
  reject(resources(""));
  reject(resources("<key>a</key>" + Sha1 + "<key>&#97;</key>" + Sha1));
  reject(resources("<key>a</key>" + Sha1 +
                   "</dict><key>files2</key><dict><key>b</key>" + Sha1));

  for (const std::string path : {"", "/", "/x", "../x", "a//b", "a/."})
    reject(resources("<key>" + path + "</key>" + Sha1));

  const std::string hash = "<key>hash</key>" + Sha1;

  for (const std::string &seal : {
           Link + Link, Link + hash, hash + hash, hash + "<key>hash2</key>" +
           Sha1, hash + "<key>cdhash</key>" + Sha1,
           hash + "<key>optional</key><string>true</string>",
           hash + "<key>unknown</key><true/>"})
    reject(resources("<key>a</key><dict>" + seal + "</dict>"));
}
