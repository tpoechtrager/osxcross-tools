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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#include <sys/stat.h>

#include "common/base/util/text.h"
#include "common/tests/harness/xar-fixtures.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

unsigned modeOf(const std::string &path) {
  struct stat info;
  REQUIRE(stat(path.c_str(), &info) == 0);
  return info.st_mode & 07777;
}

std::string writePackage(const std::string &name, const std::string &table,
                         const std::string &heap) {
  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path, harness::makeXar(table, heap)));
  return path;
}

// True for "<prefix>XXXXXX<suffix>" with six letters or digits.
bool matches(const std::string &text, const std::string &prefix,
             const std::string &suffix) {
  if (!util::startsWith(text, prefix) || !util::endsWith(text, suffix) ||
      text.size() != prefix.size() + 6 + suffix.size())
    return false;

  for (size_t i = 0; i < 6; ++i) {
    if (!isalnum(static_cast<unsigned char>(text[prefix.size() + i])))
      return false;
  }

  return true;
}

} // unnamed namespace

TEST("the Bom of a component package is written to a new directory") {
  const std::string path = writePackage(
      "bomcomp.pkg", harness::makeFileElement("1", "Bom", 0, "BOMStore"),
      "BOMStore");
  const harness::Result result = harness::runTool({"--bom", path});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  REQUIRE(util::endsWith(result.out, "\n"));
  const std::string bom = result.out.substr(0, result.out.size() - 1);
  CHECK(matches(bom, "/tmp/bomcomp.pkg.boms.", "/Bom"));
  std::string content;
  REQUIRE(ut::readFile(bom, content));
  CHECK_EQ(content, "BOMStore");
  CHECK_EQ(modeOf(bom) & 0600, 0600u);
  const std::string directory = bom.substr(0, bom.size() - 4);
  CHECK_EQ(modeOf(directory), 0700u);
  ut::removeAll(directory);
}

TEST("a product archive keeps the directory of each component") {
  const std::string component =
      "<file id=\"10\"><name>one.pkg</name><type>directory</type>" +
      harness::makeFileElement("11", "Bom", 0, "ONE") + "</file>";
  const std::string path = writePackage(
      "bomprod.pkg",
      component + harness::makeFileElement("12", "Distribution", 3, "xyz"),
      "ONExyz");
  const harness::Result result = harness::runTool({"--bom", path});
  CHECK_EQ(result.status, 0);
  const std::string bom = result.out.substr(0, result.out.size() - 1);
  CHECK(matches(bom, "/tmp/bomprod.pkg.boms.", "/one.pkg/Bom"));
  std::string content;
  REQUIRE(ut::readFile(bom, content));
  CHECK_EQ(content, "ONE");
  const std::string directory = bom.substr(0, bom.size() - 12);
  CHECK_EQ(modeOf(directory + "/one.pkg"), 0700u);
  ut::removeAll(directory);
}

TEST("a product inside a product, in each order of the table") {
  const auto directory = [](const std::string &id, const std::string &name,
                            const std::string &content) {
    return "<file id=\"" + id + "\"><name>" + name +
           "</name><type>directory</type>" + content + "</file>";
  };
  const std::string inner = directory(
      "2", "b.pkg", harness::makeFileElement("3", "Bom", 0, "TWO"));
  const std::string own = harness::makeFileElement("4", "Bom", 3, "ONE");

  // Without a Bom of the outer directory, and with one after and before the
  // nested one.
  for (const std::string &content : {inner, inner + own, own + inner}) {
    const std::string path = writePackage(
        "nested.pkg", directory("1", "a.pkg", content), "TWOONE");
    const harness::Result result = harness::runTool({"--bom", path});
    CHECK_EQ(result.status, 0);
    CHECK_EQ(result.err, "");
    const size_t end = result.out.find("/a.pkg/");
    REQUIRE(end != std::string::npos);
    const std::string root = result.out.substr(0, end);
    std::string expected = root + "/a.pkg/b.pkg/Bom\n";

    if (content != inner)
      expected = root + "/a.pkg/Bom\n" + expected;

    CHECK_EQ(result.out, expected);
    std::string bom;
    REQUIRE(ut::readFile(root + "/a.pkg/b.pkg/Bom", bom));
    CHECK_EQ(bom, "TWO");
    ut::removeAll(root);
  }
}

TEST("no Bom gives no output, and a bad package an error") {
  const std::string path = writePackage(
      "nobom.pkg", harness::makeFileElement("1", "Scripts", 0, "x"), "x");
  harness::Result result = harness::runTool({"--bom", path});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "");

  result = harness::runTool({"--bom", "nonexist.pkg"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "Could not open package to extract Bom: nonexist.pkg\n");
}
