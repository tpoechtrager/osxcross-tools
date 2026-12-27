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
#include <unistd.h>

#include <cstdio>
#include <set>
#include <sstream>

#include "common/tests/harness/xar-fixtures.h"
#include "files/expand.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

struct CpioItem {
  std::string name;
  unsigned mode;
  std::string data;
};

// A cpio archive in the portable ASCII format (odc). The items with a name in
// 'linked' are links of one file.
std::string makeCpio(const std::vector<CpioItem> &items,
                     const std::set<std::string> &linked =
                         std::set<std::string>()) {
  std::string out;

  for (size_t i = 0; i <= items.size(); ++i) {
    CpioItem item;

    if (i < items.size())
      item = items[i];
    else
      item.name = "TRAILER!!!";

    const bool link = linked.count(item.name) != 0;
    char header[80];
    snprintf(header, sizeof(header),
             "070707%06o%06o%06o%06o%06o%06o%06o%011o%06o%011o", 0,
             static_cast<unsigned>(link ? 1000 : i + 1), item.mode, 0, 0,
             link ? static_cast<unsigned>(linked.size()) : 1, 0, 1700000000,
             static_cast<unsigned>(item.name.size() + 1),
             static_cast<unsigned>(item.data.size()));
    out += header;
    out += item.name;
    out += '\0';
    out += item.data;
  }

  return out;
}

std::string member(const std::string &id, const std::string &name,
                   size_t offset, const std::string &content) {
  return harness::makeFileElement(id, name, offset, content);
}

std::string writePackage(const std::string &name, const std::string &table,
                         const std::string &heap) {
  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path, harness::makeXar(table, heap)));
  return path;
}

std::string contentOf(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

unsigned modeOf(const std::string &path) {
  struct stat info;
  REQUIRE(lstat(path.c_str(), &info) == 0);
  return info.st_mode & 07777;
}

// A package with Bom, Payload and Scripts (cpio archives of the items).
struct Package {
  Package(const std::string &name, const std::vector<CpioItem> &scripts,
          const std::vector<CpioItem> &payload,
          const std::set<std::string> &linked = std::set<std::string>()) {
    scriptsData = makeCpio(scripts);
    payloadData = makeCpio(payload, linked);
    path = writePackage(name,
                        member("1", "Bom", 0, "BOM") +
                            member("2", "Payload", 3, payloadData) +
                            member("3", "Scripts", 3 + payloadData.size(),
                                   scriptsData),
                        "BOM" + payloadData + scriptsData);
  }

  std::string path, scriptsData, payloadData;
};

const std::vector<CpioItem> ScriptItems = {
    {".", 040755, ""},
    {"./postinstall", 0100755, "#!/bin/sh\nexit 0\n"},
    {"./private", 0100700, "secret"}};
const std::vector<CpioItem> PayloadItems = {
    {".", 040755, ""},
    {"./usr", 040755, ""},
    {"./usr/bin", 040755, ""},
    {"./usr/bin/hello", 0100755, "hi\n"},
    {"./usr/bin/link", 0120777, "hello"},
    {"./usr/bin/empty", 0100644, ""},
    {"./Applications", 040755, ""}};

} // unnamed namespace

TEST("--expand keeps the Payload as a file and expands the Scripts") {
  Package package("expand.pkg", ScriptItems, PayloadItems);
  const std::string dir = ut::tmpDir() + "/expanded";
  ut::removeAll(dir);
  const harness::Result result =
      harness::runTool({"--expand", package.path, dir});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, "");
  CHECK_EQ(contentOf(dir + "/Bom"), "BOM");
  CHECK_EQ(contentOf(dir + "/Payload"), package.payloadData);
  CHECK_EQ(contentOf(dir + "/Scripts/postinstall"), "#!/bin/sh\nexit 0\n");
  CHECK_EQ(modeOf(dir + "/Scripts/postinstall"), 0755u);
  CHECK_EQ(modeOf(dir + "/Scripts/private"), 0700u);
  CHECK_EQ(modeOf(dir + "/Scripts"), 0755u);
}

TEST("--expand-full also expands the Payload, with links and empty files") {
  Package package("full.pkg", ScriptItems, PayloadItems);
  const std::string dir = ut::tmpDir() + "/expanded-full";
  ut::removeAll(dir);
  const harness::Result result =
      harness::runTool({"--expand-full", package.path, dir});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(contentOf(dir + "/Payload/usr/bin/hello"), "hi\n");
  CHECK_EQ(contentOf(dir + "/Payload/usr/bin/empty"), "");
  CHECK_EQ(modeOf(dir + "/Payload/usr/bin/hello"), 0755u);
  char link[16];
  const ssize_t length =
      readlink((dir + "/Payload/usr/bin/link").c_str(), link, sizeof(link));
  REQUIRE(length == 5);
  CHECK_EQ(std::string(link, 5), "hello");
  CHECK(ut::pathExists(dir + "/Payload/Applications"));
  CHECK_EQ(contentOf(dir + "/Scripts/postinstall"), "#!/bin/sh\nexit 0\n");
}

TEST("--expand-full writes the hard links of a payload as hard links") {
  // "c" is a link of the group with other data of the same size.
  Package package("links.pkg", ScriptItems,
                  {{".", 040755, ""},
                   {"./a", 0100755, "data"},
                   {"./b", 0100644, "data"},
                   {"./c", 0100644, "else"}},
                  {"./a", "./b", "./c"});
  const std::string dir = ut::tmpDir() + "/expanded-links";
  ut::removeAll(dir);
  const harness::Result result =
      harness::runTool({"--expand-full", package.path, dir});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  struct stat a, b, c;
  REQUIRE(lstat((dir + "/Payload/a").c_str(), &a) == 0);
  REQUIRE(lstat((dir + "/Payload/b").c_str(), &b) == 0);
  REQUIRE(lstat((dir + "/Payload/c").c_str(), &c) == 0);
  CHECK_EQ(a.st_ino, b.st_ino);
  CHECK(a.st_ino != c.st_ino);
  // The mode is that of the first entry.
  CHECK_EQ(modeOf(dir + "/Payload/b"), 0755u);
  CHECK_EQ(contentOf(dir + "/Payload/b"), "data");
  CHECK_EQ(contentOf(dir + "/Payload/c"), "else");
}

TEST("--expand refuses more than 64 GiB of data") {
  // Only the table claims the size.
  std::string table = member("1", "big", 0, "x");
  const std::string size = "<size>1</size>";
  const size_t at = table.find(size);
  REQUIRE(at != std::string::npos);
  table.replace(at, size.size(), "<size>68719476737</size>");
  const std::string pkg = writePackage("big.pkg", table, "x");
  const std::string dir = ut::tmpDir() + "/big";
  const harness::Result result = harness::runTool({"--expand", pkg, dir});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "pkgutil: 'big' would make the output larger than the "
                       "limit of 68719476736 bytes\n");
  CHECK(!ut::pathExists(dir));
}

TEST("an existing directory, a bad package and a hostile archive") {
  Package package("errors.pkg", ScriptItems, PayloadItems);
  const std::string dir = ut::tmpDir() + "/exists";
  REQUIRE(ut::makeDirs(dir));
  harness::Result result = harness::runTool({"--expand", package.path, dir});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "Error encountered while creating " + dir +
               ". Error 17: File exists\n");
  result = harness::runTool({"--expand-full", package.path, dir});
  CHECK_EQ(result.err,
           "Could not unarchive " + package.path + " (The operation "
           "couldn\xe2\x80\x99t be completed. File exists)\n");

  const std::string junk = ut::tmpDir() + "/junk.pkg";
  REQUIRE(ut::writeFile(junk, "junk"));
  result = harness::runTool({"--expand", junk, ut::tmpDir() + "/none"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "Could not open package for expansion: " + junk + "\n");
  CHECK(!ut::pathExists(ut::tmpDir() + "/none"));

  // A name that leaves the directory is refused; nothing is written outside.
  Package hostile("hostile.pkg",
                  {{".", 040755, ""}, {"./../outside", 0100644, "x"}},
                  PayloadItems);
  const std::string target = ut::tmpDir() + "/hostile-out/inner";
  ut::removeAll(ut::tmpDir() + "/hostile-out");
  REQUIRE(ut::makeDirs(ut::tmpDir() + "/hostile-out"));
  result = harness::runTool({"--expand", hostile.path, target});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "pkgutil: ");
  CHECK(!ut::pathExists(ut::tmpDir() + "/hostile-out/outside"));
  CHECK(!ut::pathExists(target + "/Scripts/../outside"));
}

TEST("the modes of a package are set whatever the umask is") {
  // The umask of the test run, or one that masks more than the usual one.
  umask(027);
  const Package package("m.pkg", ScriptItems,
                        {{".", 040755, ""},
                         {"./dir", 042775, ""},
                         {"./dir/sticky", 041777, ""},
                         {"./all", 0107777, "x"},
                         {"./none", 0100000, "x"}});
  const std::string out = ut::tmpDir() + "/out";
  const harness::Result result =
      harness::runTool({"--expand-full", package.path, out});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  // As Apple's pkgutil, without the special bits.
  CHECK_EQ(modeOf(out + "/Payload/dir"), 0775u);
  CHECK_EQ(modeOf(out + "/Payload/dir/sticky"), 0777u);
  CHECK_EQ(modeOf(out + "/Payload/all"), 0777u);
  CHECK_EQ(modeOf(out + "/Payload/none"), 0u);
}

TEST("XAR members without a mode, and one that the table names twice") {
  umask(027);
  const std::string path = writePackage(
      "r.pkg",
      member("1", "Distribution", 0, "xml") + member("2", "bg", 3, "png") +
          member("3", "bg", 6, "png"),
      "xmlpngpng");

  for (const char *command : {"--expand", "--expand-full"}) {
    const std::string out = ut::tmpDir() + "/repeated";
    ut::removeAll(out);
    const harness::Result result = harness::runTool({command, path, out});
    CHECK_EQ(result.status, 0);
    CHECK_EQ(result.err, "");
    CHECK_EQ(contentOf(out + "/bg"), "png");
    // As a new file.
    CHECK_EQ(modeOf(out + "/Distribution"), 0640u);
  }

  const std::string other = writePackage(
      "d.pkg", member("1", "bg", 0, "png") + member("2", "bg", 3, "gif"),
      "pnggif");
  const harness::Result result =
      harness::runTool({"--expand", other, ut::tmpDir() + "/differ"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "pkgutil: 'bg' collides");
}

TEST("--expand-full keeps hard links under a umask that hides the owner") {
  const Package package("h.pkg", ScriptItems,
                        {{".", 040755, ""},
                         {"./a", 0100644, "x"},
                         {"./b", 0100644, "x"}},
                        {"./a", "./b"});
  const std::string out = ut::tmpDir() + "/out";
  umask(0477);
  const harness::Result result =
      harness::runTool({"--expand-full", package.path, out});
  umask(022);
  CHECK_EQ(result.status, 0);
  struct stat a, b;
  REQUIRE(lstat((out + "/Payload/a").c_str(), &a) == 0);
  REQUIRE(lstat((out + "/Payload/b").c_str(), &b) == 0);
  CHECK_EQ(a.st_ino, b.st_ino);
  CHECK_EQ(a.st_mode & 07777, 0644u);
}

TEST("--expand keeps Scripts that cannot be decoded as a file") {
  const std::string scripts("pbz4\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 20);
  const std::string path = writePackage(
      "z.pkg", member("1", "Scripts", 0, scripts), scripts);
  const std::string out = ut::tmpDir() + "/out";
  harness::Result result = harness::runTool({"--expand", path, out});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(contentOf(out + "/Scripts"), scripts);

  result =
      harness::runTool({"--expand-full", path, ut::tmpDir() + "/full"});
  CHECK_EQ(result.status, 1);
}

TEST("--expand-full of a product inside a product") {
  const std::string payload = makeCpio({{"./f", 0100644, "data"}});
  const std::string path = writePackage(
      "n.pkg",
      "<file id=\"1\"><name>a.pkg</name><type>directory</type>"
      "<file id=\"2\"><name>b.pkg</name><type>directory</type>" +
          member("3", "Payload", 0, payload) + "</file></file>",
      payload);
  const std::string out = ut::tmpDir() + "/out";
  harness::Result result = harness::runTool({"--expand-full", path, out});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(contentOf(out + "/a.pkg/b.pkg/Payload/f"), "data");
  result = harness::runTool({"--payload-files", path});
  CHECK_EQ(result.out, "./f\n");
}

TEST("--expand-full fails for a payload that it cannot unpack") {
  const std::string text = "not a cpio archive";
  const std::string path = writePackage(
      "u.pkg", member("1", "Payload", 0, text), text);
  const std::string out = ut::tmpDir() + "/out";
  const harness::Result result =
      harness::runTool({"--expand-full", path, out});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "pkgutil: cannot unpack 'Payload': not a cpio archive\n");
  // --expand keeps it as it is.
  CHECK_EQ(harness::runTool({"--expand", path, out}).status, 0);
  CHECK_EQ(contentOf(out + "/Payload"), text);
}

TEST("--expand-full joins the segments of a marked payload") {
  // Segments of 4 bytes instead of 1 GiB.
  const std::string payload =
      makeCpio({{"./f", 0100644, "abcd"}, {"./f", 0100644, "ef"}});
  const std::string marked = "<pkg-info><payload large-segmented=\"true\" "
                             "numberOfFiles=\"1\" installKBytes=\"1\"/>"
                             "</pkg-info>";
  const std::string unmarked = "<pkg-info><payload numberOfFiles=\"1\" "
                               "installKBytes=\"1\"/></pkg-info>";
  // The first segment with two links, as a hard link has.
  std::string linked = payload;
  linked.replace(36, 6, "000002");

  const struct {
    const char *name;
    std::string payload, info;
    bool joined;
  } cases[] = {{"marked", payload, marked, true},
               {"no mark", payload, unmarked, false},
               {"a hard link", linked, marked, false}};

  for (const auto &entry : cases) {
    ut::Context context(entry.name);
    const std::string path = writePackage(
        "s.pkg",
        member("1", "LargeSegmentedPayload", 0, entry.payload) +
            member("2", "PackageInfo", entry.payload.size(), entry.info),
        entry.payload + entry.info);
    const std::string out = ut::tmpDir() + "/segmented";
    ut::removeAll(out);
    std::ostringstream unused, err;
    const int status =
        files::expandPackage(path, out, true, unused, err, 4);

    if (entry.joined) {
      CHECK_EQ(status, 0);
      CHECK_EQ(contentOf(out + "/LargeSegmentedPayload/f"), "abcdef");
    } else {
      CHECK_EQ(status, 1);
      CHECK_CONTAINS(err.str(), "collides with another entry");
    }
  }
}
