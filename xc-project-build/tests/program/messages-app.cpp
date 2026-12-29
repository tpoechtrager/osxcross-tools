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

// An iMessage app with its extension (tests/projects/messages-app). The SDKs,
// the compiler and the program of Apple's are fakes, and actool is one unless
// a test says otherwise.

#include <string>
#include <vector>

#include <pwd.h>
#include <unistd.h>

#include "common/base/util/file.h"
#include "common/tests/harness/macho-fixtures.h"
#include "common/tests/harness/python.h"
#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/signed-archive.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// An actool that appends its arguments to a file.
std::string writeActool() {
  const std::string path = ut::tmpDir() + "/actool";
  REQUIRE(ut::writeFile(
      path,
      "#!/bin/sh\n"
      "echo \"$*\" >> \"$0.log\"\n"
      "case $* in *--version*) echo 'short-bundle-version 99'; exit 0 ;; esac\n"
      "while [ $# -gt 0 ]; do\n"
      "  case $1 in\n"
      "  --compile) mkdir -p \"$2\" && echo car > \"$2/Assets.car\" ;;\n"
      "  --output-partial-info-plist) echo '<plist version=\"1.0\"><dict/>"
      "</plist>' > \"$2\" ;;\n"
      "  esac\n"
      "  shift\n"
      "done\n",
      0755));
  return path;
}

ut::RunResult runIn(const std::string &dir, const std::string &action,
                    const std::vector<std::string> &more = {},
                    const std::string &actool = std::string()) {
  const std::string bin = harness::makeFakeToolchain();
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  std::vector<std::string> args = {
      "-scheme", "Ext", "-destination", "generic/platform=iOS",
      "-derivedDataPath", ut::tmpDir() + "/dd", "-archivePath",
      ut::tmpDir() + "/A.xcarchive", "CODE_SIGNING_ALLOWED=NO", action};
  args.insert(args.end(), more.begin(), more.end());
  return harness::runProgram(args, dir,
                             {"PATH=" + bin + ":/usr/bin:/bin",
                              std::string("USER=") + user->pw_name,
                              "ACTOOL=" +
                                  (actool.empty() ? writeActool() : actool)});
}

// A copy of another name, which the archive does not keep.
void writeStub(const std::string &dir, const std::string &name = "Stub") {
  REQUIRE(ut::writeFile(dir + "/" + name,
                        util::toString(harness::readMachO("arm64-ios")),
                        0755));
}

// Gives both targets the stickers icon set "Icon" with the files that the
// extension and the app need.
void addStickersIcon(const std::string &dir) {
  harness::runPython(
      "import json, os, struct, zlib\n"
      "def chunk(t, d):\n"
      "    return (struct.pack('>I', len(d)) + t + d +\n"
      "            struct.pack('>I', zlib.crc32(t + d)))\n"
      "out = 'messages-app/Assets.xcassets/Icon.stickersiconset'\n"
      "os.mkdir(out)\n"
      "images = []\n"
      "for idiom, size, scale, w, h in [('iphone', '29x29', 2, 58, 58),\n"
      "        ('iphone', '60x45', 2, 120, 90),\n"
      "        ('ios-marketing', '1024x768', 1, 1024, 768),\n"
      "        ('ios-marketing', '1024x1024', 1, 1024, 1024)]:\n"
      "    name = '%s-%s.png' % (idiom, size)\n"
      "    open(out + '/' + name, 'wb').write(b'\\x89PNG\\r\\n\\x1a\\n' +\n"
      "        chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +\n"
      "        chunk(b'IDAT', zlib.compress((b'\\0' + b'abc' * w) * h)) +\n"
      "        chunk(b'IEND', b''))\n"
      "    images.append(dict(idiom=idiom, size=size, scale='%dx' % scale,\n"
      "        filename=name))\n"
      "    if size == '1024x768':\n"
      "        images[-1]['platform'] = 'ios'\n"
      "json.dump(dict(images=images), open(out + '/Contents.json', 'w'))\n");

  const std::string file = dir + "/messages-app.xcodeproj/project.pbxproj";
  std::string project;
  REQUIRE(ut::readFile(file, project));
  const std::string name = "APPICON_NAME = AppIcon;";
  for (size_t at; (at = project.find(name)) != std::string::npos;)
    project.replace(at, name.size(), "APPICON_NAME = Icon;");
  // The extension of the project names no icon.
  const std::string id = "PRODUCT_BUNDLE_IDENTIFIER = org.example.a.Ext;";
  const std::string setting = " ASSETCATALOG_COMPILER_APPICON_NAME = Icon;";
  for (size_t at = 0; (at = project.find(id, at)) != std::string::npos;
       at += id.size() + setting.size())
    project.insert(at + id.size(), setting);
  REQUIRE(ut::writeFile(file, project));
}

} // unnamed namespace

TEST("an archive of an iMessage app") {
  const std::string dir = harness::copyProject("messages-app");
  writeStub(dir);
  const ut::RunResult result = runIn(dir, "archive");

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  const std::string archive = ut::tmpDir() + "/A.xcarchive";
  const std::string app = archive + "/Products/Applications/Msg.app";
  const std::string program =
      util::toString(harness::readMachO("arm64-ios"));
  std::string data;
  REQUIRE(ut::readFile(app + "/Msg", data));
  CHECK(data == program);
  REQUIRE(ut::readFile(archive + "/MessagesApplicationSupport/"
                                 "MessagesApplicationStub",
                       data));
  CHECK(data == program);
  CHECK(ut::pathExists(app + "/PlugIns/Ext.appex/Ext"));
  REQUIRE(ut::readFile(app + "/Info.plist", data));
  CHECK_CONTAINS(data, "LSApplicationLaunchProhibited");

  REQUIRE(ut::readFile(ut::tmpDir() + "/actool.log", data));
  CHECK_CONTAINS(data, " --stickers-icon-role host-app ");
  CHECK_CONTAINS(data, " --include-sticker-content --stickers-icon-role "
                       "extension ");
  CHECK_NOT_CONTAINS(data, "--standalone-icon-behavior");
}

TEST("an iMessage app with a stickers icon is archived and exported") {
  harness::requirePython();
  const std::string dir = harness::copyProject("messages-app");
  writeStub(dir);
  addStickersIcon(dir);
  // The PKI and the profiles of the export tests, without their archive.
  const harness::SignedArchive signing;
  REQUIRE(util::removeTree(signing.path));
  ut::RunResult result = runIn(dir, "archive",
                               {"DEVELOPMENT_TEAM=TEAM123456"}, UT_ACTOOL);

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  const std::string app = ut::tmpDir() + "/A.xcarchive/Products/Applications/"
                                         "Msg.app";
  const std::string appex = app + "/PlugIns/Ext.appex";
  CHECK(ut::pathExists(appex + "/Assets.car"));
  CHECK(ut::pathExists(appex + "/Icon60x45@2x.png"));
  CHECK(ut::pathExists(app + "/Icon60x60@2x.png"));
  std::string data;
  REQUIRE(ut::readFile(appex + "/Info.plist", data));
  CHECK_CONTAINS(data, "MSMessagesExtensionStoreIconName");
  CHECK_CONTAINS(data, "Icon60x45");
  REQUIRE(ut::readFile(app + "/Info.plist", data));
  CHECK_CONTAINS(data, "CFBundleIcons");
  CHECK_CONTAINS(data, "Icon29x29");

  // The fake compiler writes no program that can be signed.
  writeStub(appex, "Ext");
  const std::string options = ut::tmpDir() + "/options.plist";
  REQUIRE(ut::writeFile(
      options,
      "<plist version=\"1.0\"><dict><key>method</key><string>release-testing"
      "</string><key>provisioningProfiles</key><dict><key>org.example.a"
      "</key><string>adhoc</string><key>org.example.a.Ext</key><string>adhoc"
      "</string></dict></dict></plist>\n"));
  result = harness::runProgram(
      {"-exportArchive", "-archivePath", ut::tmpDir() + "/A.xcarchive",
       "-exportPath", ut::tmpDir() + "/out", "-exportOptionsPlist", options,
       "-provisioningProfilePath", signing.profiles,
       "OTHER_CODE_SIGN_FLAGS=--keychain " + signing.keys +
           " --timestamp=none"},
      ut::tmpDir(),
      {std::string("CODESIGN=") + UT_CODESIGN, "PATH=/usr/bin:/bin",
       "XB_TEST_PROFILE_ROOT=" + signing.pki + "/root.der"});

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  harness::runPython(
      "import zipfile\n"
      "n = zipfile.ZipFile('out/Msg.ipa').namelist()\n"
      "p = 'Payload/Msg.app/PlugIns/Ext.appex/'\n"
      "for name in ['Assets.car', 'Icon60x45@2x.png', '_CodeSignature/"
      "CodeResources']:\n"
      "    assert p + name in n, n\n"
      "assert 'Payload/Msg.app/Icon60x60@2x.png' in n, n\n");
}

TEST("an iMessage app without the program of Apple's") {
  const std::string dir = harness::copyProject("messages-app");
  const ut::RunResult result = runIn(dir, "build");
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err,
                 "Stub' for the product does not exist. "
                 "MESSAGES_APPLICATION_PRODUCT_BINARY_SOURCE_PATH names it");
}

TEST("sticker packs are not built") {
  const std::string dir = harness::copyProject("messages-app");
  writeStub(dir);
  const std::string file = dir + "/messages-app.xcodeproj/project.pbxproj";
  std::string project;
  REQUIRE(ut::readFile(file, project));
  const std::string type = ".app-extension.messages\"";
  REQUIRE(project.find(type) != std::string::npos);
  project.replace(project.find(type), type.size(),
                  ".app-extension.messages-sticker-pack\"");
  REQUIRE(ut::writeFile(file, project));
  const ut::RunResult result = runIn(dir, "build");
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err,
                 "the product type 'com.apple.product-type.app-extension."
                 "messages-sticker-pack' is not supported");
}

TEST("an iMessage app gets no scheme of its own") {
  const std::string dir = harness::copyProject("messages-app");
  const std::string bin = harness::makeFakeToolchain();
  const ut::RunResult result = harness::runProgram(
      {"-list"}, dir, {"PATH=" + bin + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Schemes:\n        Ext\n\n");
}
