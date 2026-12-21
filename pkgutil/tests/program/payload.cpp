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

#include <cstdio>
#include <cstring>

#include "common/tests/harness/python.h"
#include "common/tests/harness/xar-fixtures.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A cpio archive in the portable ASCII format (odc) with empty entries.
std::string makeCpio(const std::vector<std::string> &names) {
  std::string out;
  size_t inode = 1;

  for (size_t i = 0; i <= names.size(); ++i) {
    const std::string name = i < names.size() ? names[i] : "TRAILER!!!";
    const unsigned mode = i == names.size() ? 0 : 040755;
    char header[80];
    snprintf(header, sizeof(header), "070707%06o%06o%06o%06o%06o%06o%06o%011o"
             "%06o%011o",
             0, static_cast<unsigned>(inode++), mode, 0, 0, 1, 0, 0,
             static_cast<unsigned>(name.size() + 1), 0);
    out += header;
    out += name;
    out += '\0';
  }

  return out;
}

// A <file> directory element with a Payload in it, at 'offset' of the heap.
std::string component(const std::string &name, const std::string &id,
                      size_t offset, const std::string &payload) {
  return "<file id=\"" + id + "\"><name>" + name +
         "</name><type>directory</type>" +
         harness::makeFileElement(id + "0", "Payload", offset, payload) +
         "</file>";
}

std::string writePackage(const std::string &name, const std::string &table,
                         const std::string &heap) {
  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path, harness::makeXar(table, heap)));
  return path;
}

} // unnamed namespace

TEST("the paths of the payload of a component package, in archive order") {
  const std::vector<std::string> names = {".",     "./usr",       "./usr/bin",
                                          "./usr/bin/hello", "./Applications"};
  const std::string payload = makeCpio(names);
  const std::string path =
      writePackage("comp.pkg",
                   harness::makeFileElement("1", "Payload", 0, payload) +
                       harness::makeFileElement("2", "PackageInfo", 0,
                                                payload),
                   payload);
  const harness::Result result =
      harness::runTool({"--payload-files", path});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out,
           ".\n./usr\n./usr/bin\n./usr/bin/hello\n./Applications\n");
  CHECK_EQ(result.err, "");
}

TEST("a product archive lists its components, a gzip payload works") {
  harness::requirePython();
  const std::string first = makeCpio({".", "./a"});
  const std::string second = makeCpio({".", "./b", "./b/c"});
  REQUIRE(ut::writeFile(ut::tmpDir() + "/second.cpio", second));
  harness::runPython("import gzip\n"
                     "open('second.gz','wb').write(gzip.compress("
                     "open('second.cpio','rb').read()))\n");
  std::string gz;
  REQUIRE(ut::readFile(ut::tmpDir() + "/second.gz", gz));
  const std::string path = writePackage(
      "product.pkg",
      "<file id=\"1\"><name>Distribution</name><type>file</type></file>" +
          component("one.pkg", "10", 0, first) +
          component("two.pkg", "20", first.size(), gz),
      first + gz);
  const harness::Result result =
      harness::runTool({"--payload-files", path});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, ".\n./a\n.\n./b\n./b/c\n");
}

TEST("no payload, and files that cannot be listed") {
  const std::string path = writePackage(
      "nopayload.pkg",
      harness::makeFileElement("1", "Scripts", 0, "x"), "x");
  harness::Result result = harness::runTool({"--payload-files", path});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "");

  const std::string junk = ut::tmpDir() + "/junk.pkg";
  REQUIRE(ut::writeFile(junk, "junk"));
  result = harness::runTool({"--payload-files", junk});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "Could not open package to list files: " + junk + "\n");
  result = harness::runTool({"--payload-files", "nonexist.pkg"});
  CHECK_EQ(result.err,
           "Could not open package to list files: nonexist.pkg\n");

  // A payload that is not a cpio archive, and a cut-off one.
  const std::string notCpio = writePackage(
      "notcpio.pkg", harness::makeFileElement("1", "Payload", 0, "hello"),
      "hello");
  result = harness::runTool({"--payload-files", notCpio});
  CHECK_EQ(result.status, 1);
  const std::string cut = makeCpio({".", "./x"}).substr(0, 100);
  const std::string cutPath = writePackage(
      "cut.pkg", harness::makeFileElement("1", "Payload", 0, cut), cut);
  result = harness::runTool({"--payload-files", cutPath});
  CHECK_EQ(result.status, 1);
}
