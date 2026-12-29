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
#include <cstdlib>
#include <unistd.h>

#include "common/base/platform/attributes.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const char *const Info =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
    "<pkg-info identifier=\"a.b\" version=\"1\" format-version=\"2\">\n"
    "    <payload numberOfFiles=\"99\" installKBytes=\"99\"/>\n"
    "    <unknown-element kept=\"yes\"/>\n"
    "</pkg-info>\n";

// A component as --expand-full writes it, with a payload of the root and
// five entries.
void makeFullComponent(const std::string &dir) {
  REQUIRE(ut::makeDirs(dir + "/Payload/usr/empty"));
  REQUIRE(ut::writeFile(dir + "/PackageInfo", Info));
  REQUIRE(ut::writeFile(dir + "/Bom", "old"));
  REQUIRE(ut::writeFile(dir + "/Payload/usr/tool", std::string(5000, 't')));
  REQUIRE(ut::writeFile(dir + "/Payload/usr/._loose", "not AppleDouble"));
  REQUIRE(ut::makeSymlink("tool", dir + "/Payload/usr/link"));
  chmod((dir + "/Payload/usr/tool").c_str(), 0751);
}

std::string readText(const std::string &path) {
  std::string text;
  REQUIRE(ut::readFile(path, text));
  return text;
}

// The first bytes of the member 'name' of 'package', unpacked with --expand.
std::string payloadStart(const std::string &package, const std::string &name) {
  const std::string out = package + "-expanded";
  ut::removeAll(out);
  REQUIRE(harness::runTool({"--expand", package, out}).status == 0);
  return readText(out + "/" + name).substr(0, 4);
}

harness::Result flattenFull(const std::string &dir, const std::string &pkg) {
  return harness::runTool({"--flatten-full", dir, pkg});
}

void checkPayload(const std::string &payload) {
  CHECK_EQ(readText(payload + "/usr/tool"), std::string(5000, 't'));
  CHECK_EQ(readText(payload + "/usr/._loose"), "not AppleDouble");
  struct stat info;
  REQUIRE(stat((payload + "/usr/tool").c_str(), &info) == 0);
  CHECK_EQ(info.st_mode & 07777u, 0751u);
  char target[8];
  CHECK_EQ(readlink((payload + "/usr/link").c_str(), target, sizeof(target)),
           4);
  CHECK(ut::pathExists(payload + "/usr/empty"));
}

} // unnamed namespace

TEST("--flatten-full packs the payload of a component again") {
  const std::string dir = ut::tmpDir() + "/full";
  makeFullComponent(dir);
  const std::string pkg = ut::tmpDir() + "/full.pkg";
  harness::Result result = flattenFull(dir, pkg);
  REQUIRE(result.status == 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(payloadStart(pkg, "Payload").substr(0, 2), "\x1f\x8b");

  const std::string out = ut::tmpDir() + "/full-out";
  result = harness::runTool({"--expand-full", pkg, out});
  CHECK_EQ(result.status, 0);
  checkPayload(out + "/Payload");

  // The root, usr, empty, tool, ._loose and link.
  const std::string info = readText(out + "/PackageInfo");
  CHECK(info.find("numberOfFiles=\"6\"") != std::string::npos);
  CHECK(info.find("installKBytes=\"99\"") == std::string::npos);
  CHECK(info.find("<unknown-element kept=\"yes\"/>") != std::string::npos);

  result = harness::runTool({"--payload-files", pkg});
  CHECK_EQ(result.out,
           ".\n./usr\n./usr/._loose\n./usr/empty\n./usr/link\n./usr/tool\n");
  result = harness::runTool({"--bom", pkg});
  CHECK_EQ(result.status, 0);
}

TEST("--flatten-full keeps the compression that --expand-full recorded") {
  const std::string dir = ut::tmpDir() + "/compression";
  makeFullComponent(dir);

  if (!platform::writeEntryAttribute(
          dir, "com.apple.PackageKit.PayloadEncoding", {4, 0, 0, 0}))
    SKIP("the file system takes no extended attributes");

  const std::string pkg = ut::tmpDir() + "/compression.pkg";
  REQUIRE(flattenFull(dir, pkg).status == 0);
  CHECK_EQ(payloadStart(pkg, "Payload"), "pbzx");

  REQUIRE(platform::writeEntryAttribute(
      dir, "com.apple.PackageKit.PayloadEncoding", {5, 0, 0, 0}));
  const harness::Result result = flattenFull(dir, pkg);
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "pkgutil: warning: the compression of the payload of "
                       "'' cannot be written, gzip is used\n");
  CHECK_EQ(payloadStart(pkg, "Payload").substr(0, 2), "\x1f\x8b");
}

TEST("--flatten-full packs each component of a product archive") {
  const std::string dir = ut::tmpDir() + "/full-product";
  REQUIRE(ut::makeDirs(dir + "/Resources"));
  REQUIRE(ut::writeFile(dir + "/Distribution", "<installer-gui-script/>\n"));
  REQUIRE(ut::writeFile(dir + "/Resources/readme", "r"));
  makeFullComponent(dir + "/a.pkg");
  makeFullComponent(dir + "/b.pkg");
  REQUIRE(ut::writeFile(dir + "/b.pkg/extra", "x"));
  const std::string pkg = ut::tmpDir() + "/full-product.pkg";
  harness::Result result = flattenFull(dir, pkg);
  REQUIRE(result.status == 0);
  CHECK_EQ(result.err, "pkgutil: warning: 'b.pkg/extra' is no part of a "
                       "component and is left out\n");

  const std::string out = ut::tmpDir() + "/full-product-out";
  REQUIRE(harness::runTool({"--expand-full", pkg, out}).status == 0);
  checkPayload(out + "/a.pkg/Payload");
  checkPayload(out + "/b.pkg/Payload");
  CHECK_EQ(readText(out + "/Resources/readme"), "r");
  CHECK_EQ(readText(out + "/Distribution"), "<installer-gui-script/>\n");
  CHECK(!ut::pathExists(out + "/b.pkg/extra"));
}

TEST("--flatten-full of a component without a payload keeps its PackageInfo") {
  const std::string dir = ut::tmpDir() + "/no-payload";
  makeFullComponent(dir);
  ut::removeAll(dir + "/Payload");
  const std::string pkg = ut::tmpDir() + "/no-payload.pkg";
  REQUIRE(flattenFull(dir, pkg).status == 0);
  const std::string out = ut::tmpDir() + "/no-payload-out";
  REQUIRE(harness::runTool({"--expand", pkg, out}).status == 0);
  CHECK_EQ(readText(out + "/PackageInfo"), Info);
  CHECK(!ut::pathExists(out + "/Bom"));
}

TEST("--flatten-full names the payload of a large package as such") {
  const std::string dir = ut::tmpDir() + "/large";
  makeFullComponent(dir);
  REQUIRE(rename((dir + "/Payload").c_str(),
                 (dir + "/LargeSegmentedPayload").c_str()) == 0);
  const std::string pkg = ut::tmpDir() + "/large.pkg";
  REQUIRE(flattenFull(dir, pkg).status == 0);
  CHECK_EQ(payloadStart(pkg, "LargeSegmentedPayload").substr(0, 2),
           "\x1f\x8b");
  CHECK(readText(pkg + "-expanded/PackageInfo")
            .find("large-segmented=\"true\"") != std::string::npos);
}

TEST("--flatten-full refuses a directory that it cannot pack") {
  const std::string pkg = ut::tmpDir() + "/refused.pkg";
  const std::string dir = ut::tmpDir() + "/refused";
  const auto check = [&](const std::string &message) {
    ut::removeAll(pkg);
    const harness::Result result = flattenFull(dir, pkg);
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.err, "pkgutil: " + message + "\n");
    CHECK(!ut::pathExists(pkg));
    ut::removeAll(dir);
  };

  REQUIRE(ut::makeDirs(dir));
  REQUIRE(ut::writeFile(dir + "/PackageInfo", Info));
  REQUIRE(ut::writeFile(dir + "/Payload", "cpio"));
  check("'Payload' is not a directory");

  makeFullComponent(dir);
  REQUIRE(ut::makeDirs(dir + "/LargeSegmentedPayload"));
  check("'LargeSegmentedPayload' and 'Payload' are both there");

  makeFullComponent(dir);
  REQUIRE(ut::writeFile(dir + "/PackageInfo", "junk"));
  check("'PackageInfo' is not a <pkg-info> document");

  REQUIRE(ut::makeDirs(dir + "/a.pkg/Payload"));
  check("'a.pkg' has no PackageInfo file");

  REQUIRE(ut::makeDirs(dir + "/files/Payload"));
  check("'files/Payload' is in a directory that is no component");

  makeFullComponent(dir);
  REQUIRE(mkfifo((dir + "/Payload/fifo").c_str(), 0600) == 0);
  check("'Payload/fifo' is a FIFO, socket or device, which --flatten does "
        "not store");
}
