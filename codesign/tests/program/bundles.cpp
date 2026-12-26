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

// Bundles through the command line.

#if defined(__APPLE__) || defined(__linux__)
#include <sys/xattr.h>
#elif defined(__FreeBSD__)
#include <sys/types.h>
#include <sys/extattr.h>
#endif

#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>

#include "bundle/changes.h"
#include "common/base/util/file.h"
#include "harness/bundles.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("sign, verify, display and unsign an app") {
  const std::string app = harness::makeMacApp();
  ut::RunResult result =
      harness::runCodesign({"-s", "-", "--deep", "-v", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, app + ": signed bundle with Mach-O thin "
                                   "(arm64) [com.example.app]\n");

  result = harness::runCodesign({"--verify", "--deep", "-v", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, app + ": valid on disk\n" + app +
                           ": satisfies its Designated Requirement\n");

  result = harness::runCodesign({"-dv", app});
  // Without CFBundlePackageType APPL, Apple's codesign does not call it an
  // app bundle.
  CHECK_CONTAINS(result.err, "/App.app/Contents/MacOS/App\n"
                             "Identifier=com.example.app\n"
                             "Format=bundle with Mach-O thin (arm64)\n");
  CHECK_CONTAINS(result.err, "Info.plist entries=2\n");
  CHECK_CONTAINS(result.err, "Sealed Resources version=2 rules=13 files=6\n");

  result = harness::runCodesign({"-s", "-", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": is already signed\n");

  REQUIRE(ut::writeFile(app + "/Contents/Resources/a.txt", "x"));
  // As Apple's codesign on macOS 26: the list of files from -vv on, on
  // the standard output.
  result = harness::runCodesign({"-v", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": a sealed resource is missing or invalid\n");
  CHECK_EQ(result.out, "");
  result = harness::runCodesign({"-vv", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": a sealed resource is missing or invalid\n");
  CHECK_EQ(result.out, "file modified: " + util::getRealPath(app) +
                           "/Contents/Resources/a.txt\n");

  result = harness::runCodesign({"--remove-signature", app});
  CHECK_EQ(result.exitCode, 0);
  // Apple's codesign leaves the empty directory.
  CHECK(!ut::pathExists(app + "/Contents/_CodeSignature/CodeResources"));
  CHECK(ut::pathExists(app + "/Contents/_CodeSignature"));
  result = harness::runCodesign({"-v", app});
  CHECK_EQ(result.err, app + ": code object is not signed at all\n"
                              "In architecture: arm64\n");
}

TEST("a bundle signature that cannot be removed leaves the executable") {
  if (!geteuid())
    SKIP("root writes into any directory");

  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  util::Bytes before, after;
  REQUIRE(util::readRegularFile(app + "/Contents/MacOS/App", before));
  const std::string directory = app + "/Contents/_CodeSignature";
  REQUIRE(chmod(directory.c_str(), 0500) == 0);
  CHECK_EQ(harness::runCodesign({"--remove-signature", app}).exitCode, 1);
  REQUIRE(chmod(directory.c_str(), 0700) == 0);
  REQUIRE(util::readRegularFile(app + "/Contents/MacOS/App", after));
  CHECK(before == after);
  CHECK_EQ(harness::runCodesign({"-v", app}).exitCode, 0);
}

TEST("removing no signature makes no _CodeSignature") {
  const std::string app = harness::makeMacApp();
  CHECK_EQ(harness::runCodesign({"--remove-signature", app}).exitCode, 0);
  CHECK(!ut::pathExists(app + "/Contents/_CodeSignature"));
}

TEST("an app bundle has the package type APPL") {
  const std::string app = harness::makeMacApp();
  REQUIRE(ut::writeFile(
      app + "/Contents/Info.plist",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">"
      "<dict><key>CFBundleIdentifier</key><string>com.example.app</string>"
      "<key>CFBundleExecutable</key><string>App</string>"
      "<key>CFBundlePackageType</key><string>APPL</string></dict>"
      "</plist>\n"));
  ut::RunResult result = harness::runCodesign({"-s", "-", "--deep", app});
  CHECK_EQ(result.exitCode, 0);
  result = harness::runCodesign({"-dv", app});
  CHECK_CONTAINS(result.err, "Format=app bundle with Mach-O thin (arm64)\n");

  // The name does not count.
  const std::string framework =
      app + "/Contents/Frameworks/Lib.framework/Versions/A/Resources";
  REQUIRE(ut::writeFile(
      framework + "/Info.plist",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">"
      "<dict><key>CFBundleIdentifier</key><string>com.example.lib</string>"
      "<key>CFBundleExecutable</key><string>Lib</string>"
      "<key>CFBundlePackageType</key><string>APPL</string></dict>"
      "</plist>\n"));
  result = harness::runCodesign(
      {"-f", "-s", "-", app + "/Contents/Frameworks/Lib.framework"});
  CHECK_EQ(result.exitCode, 0);
  result = harness::runCodesign(
      {"-dv", app + "/Contents/Frameworks/Lib.framework"});
  CHECK_CONTAINS(result.err, "Format=app bundle with Mach-O thin (arm64)\n");
}

TEST("a framework is signed in its current version") {
  harness::makeMacApp();
  const std::string framework =
      ut::tmpDir() + "/App.app/Contents/Frameworks/Lib.framework";
  ut::RunResult result = harness::runCodesign({"-s", "-", framework});
  CHECK_EQ(result.exitCode, 0);
  CHECK(ut::pathExists(framework + "/Versions/A/_CodeSignature/"
                                   "CodeResources"));
  result = harness::runCodesign({"-dv", framework});
  CHECK_CONTAINS(result.err, "Format=bundle with Mach-O thin (arm64)\n");

  result = harness::runCodesign(
      {"-v", "--bundle-version", "B", framework});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, framework + ": bundle format unrecognized, invalid, "
                                   "or unsuitable\n");
}

TEST("a bundle is known by its directories, not by its name") {
  harness::makeMacApp();
  const std::string framework = ut::tmpDir() + "/Lib";
  REQUIRE(rename((ut::tmpDir() + "/App.app/Contents/Frameworks/"
                                 "Lib.framework").c_str(),
                 framework.c_str()) == 0);
  ut::RunResult result = harness::runCodesign({"-s", "-", framework});
  CHECK_EQ(result.exitCode, 0);
  CHECK(ut::pathExists(framework + "/Versions/A/_CodeSignature/"
                                   "CodeResources"));
  result = harness::runCodesign({"-v", framework});
  CHECK_EQ(result.exitCode, 0);

  const std::string app = ut::tmpDir() + "/App";
  REQUIRE(rename((ut::tmpDir() + "/App.app").c_str(), app.c_str()) == 0);
  result = harness::runCodesign({"-s", "-", "--deep", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK(ut::pathExists(app + "/Contents/_CodeSignature/CodeResources"));
}

TEST("a directory that is not a bundle") {
  REQUIRE(ut::makeDirs(ut::tmpDir() + "/plain"));
  const ut::RunResult result =
      harness::runCodesign({"-s", "-", ut::tmpDir() + "/plain"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, ut::tmpDir() + "/plain: bundle format unrecognized, "
                                      "invalid, or unsuitable\n");
}

TEST("the stapled ticket and the store receipt are not sealed") {
  // Apple's codesign leaves out Contents/CodeResources, where stapler
  // puts the notarization ticket, and Contents/_MASReceipt. Before, a
  // notarized app from macOS failed with "file added".
  const std::string app = harness::makeMacApp();
  REQUIRE(ut::makeDirs(app + "/Contents/_MASReceipt"));
  REQUIRE(ut::writeFile(app + "/Contents/_MASReceipt/receipt", "receipt"));
  ut::RunResult result = harness::runCodesign({"-s", "-", "--deep", app});
  REQUIRE(result.exitCode == 0);

  const harness::BundleCheck check =
      harness::checkBundle(app + "/Contents", app + "/Contents/MacOS/App",
                           app + "/Contents/Info.plist");
  CHECK_EQ(check.errors, "");
  CHECK_NOT_CONTAINS(check.files2, "_MASReceipt");

  REQUIRE(ut::writeFile(app + "/Contents/CodeResources", "ticket"));
  REQUIRE(ut::writeFile(app + "/Contents/_MASReceipt/receipt", "changed"));
  result = harness::runCodesign({"-v", "--strict", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
}

TEST("a stapled ticket is shown from -dvv on") {
  // As Apple's codesign on macOS 26 shows it for a notarized app.
  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  ut::RunResult result = harness::runCodesign({"-dvv", app});
  CHECK_NOT_CONTAINS(result.err, "Notarization Ticket");

  REQUIRE(ut::writeFile(app + "/Contents/CodeResources", "ticket"));
  result = harness::runCodesign({"-dvv", app});
  CHECK_CONTAINS(result.err, "Signature=adhoc\nNotarization Ticket=stapled\n"
                             "Info.plist entries=2\n");
  result = harness::runCodesign({"-dv", app});
  CHECK_NOT_CONTAINS(result.err, "Notarization Ticket");
}

TEST("CSFlags in Info.plist sets the flags") {
  const std::string app = harness::makeMacApp();
  REQUIRE(ut::writeFile(
      app + "/Contents/Info.plist",
      "<plist><dict><key>CFBundleIdentifier</key><string>com.example.app"
      "</string><key>CFBundleExecutable</key><string>App</string>"
      "<key>CSFlags</key><string>runtime</string></dict></plist>\n"));
  const std::vector<std::string> sign = {"-f", "-s", "-", "--deep"};
  const auto run = [&](std::vector<std::string> more) {
    std::vector<std::string> args = sign;
    args.insert(args.end(), more.begin(), more.end());
    args.push_back(app);
    REQUIRE(harness::runCodesign(args).exitCode == 0);
    return harness::runCodesign({"-dv", app}).err;
  };

  CHECK_CONTAINS(run({}), "flags=0x10002(adhoc,runtime)");
  // -o wins, and CSFlags wins over the old flags.
  CHECK_CONTAINS(run({"-o", "kill"}), "flags=0x202(adhoc,kill)");
  CHECK_CONTAINS(run({"--preserve-metadata=flags,runtime"}),
                 "flags=0x10002(adhoc,runtime)");
}

TEST("a changed Info.plist") {
  // The messages of Apple's codesign on macOS 26 for an app whose
  // Info.plist changed after signing: only the Info.plist line of -d
  // changes, and -v names the architecture of a thin executable, too.
  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  std::string info;
  REQUIRE(ut::readFile(app + "/Contents/Info.plist", info));
  REQUIRE(ut::writeFile(app + "/Contents/Info.plist", info + "<!-- x -->\n"));

  ut::RunResult result = harness::runCodesign({"-v", "--strict", "-v", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": invalid Info.plist (plist or signature have "
                             "been modified)\nIn architecture: arm64\n");

  result = harness::runCodesign({"-dv", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, "\nInfo.plist=not bound\n");
}

TEST("ignore-resources skips the manifest, nested code and resources") {
  const std::string app = harness::makeMacApp();
  const std::string contents = app + "/Contents/";
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  REQUIRE(ut::writeFile(contents + "Resources/a.txt", "changed"));
  CHECK_EQ(harness::runCodesign({"-v", app}).exitCode, 1);
  CHECK_EQ(harness::runCodesign({"-v", "--ignore-resources", app}).exitCode,
           0);

  REQUIRE(ut::writeFile(contents + "MacOS/helper", "changed"));
  REQUIRE(std::remove((contents + "_CodeSignature/CodeResources").c_str()) ==
          0);
  const auto result = harness::runCodesign(
      {"-vvv", "--ignore-resources", "--deep", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, app + ": valid on disk (not all contents verified)\n" +
                           app + ": satisfies its Designated Requirement\n");
}

TEST("ignore-resources still checks Info.plist and the executable") {
  const std::string app = harness::makeMacApp();
  const std::string info = app + "/Contents/Info.plist";
  const std::string main = app + "/Contents/MacOS/App";
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  std::string data;
  REQUIRE(ut::readFile(info, data));
  REQUIRE(ut::writeFile(info, data + "\n"));
  CHECK_CONTAINS(harness::runCodesign({"-v", "--ignore-resources", app}).err,
                 "invalid Info.plist");
  REQUIRE(ut::writeFile(info, data));
  REQUIRE(ut::readFile(main, data));
  REQUIRE(data.size() > 4096);
  data[4096] ^= 1;
  REQUIRE(ut::writeFile(main, data));
  CHECK_CONTAINS(harness::runCodesign({"-v", "--ignore-resources", app}).err,
                 "invalid signature");
}

TEST("strict symlinks resolves chains and checks the sealed destination") {
  const std::string app = harness::makeMacApp();
  const std::string dir = app + "/Contents/Resources/";
  REQUIRE(ut::makeSymlink("link", dir + "chain"));
  REQUIRE(ut::makeSymlink("../MacOS/App", dir + "main"));
  REQUIRE(ut::makeSymlink("en.lproj", dir + "directory"));
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", "--strict=symlinks", app}).exitCode,
           0);
  REQUIRE(ut::writeFile(ut::tmpDir() + "/outside", "outside"));
  const std::string link = dir + "bad";
  const std::string targets[] = {"missing", "bad", "../../../outside",
                                 "../Info.plist", ".DS_Store", dir + "a.txt"};

  for (const std::string &target : targets) {
    ut::Context context(target);
    REQUIRE(ut::makeSymlink(target, link));
    REQUIRE(harness::runCodesign({"-fs", "-", app}).exitCode == 0);
    CHECK_EQ(harness::runCodesign({"-v", app}).exitCode, 0);
    const auto strict =
        harness::runCodesign({"-v", "--strict=symlinks", app});
    CHECK_EQ(strict.exitCode, 1);
    CHECK_EQ(strict.err,
             app + ": invalid destination for symbolic link in bundle\n");
    CHECK_EQ(harness::runCodesign({"-v", "--strict", app}).exitCode, 1);
    CHECK_EQ(harness::runCodesign({"-v", "--strict=all", "--no-strict", app})
                 .exitCode, 0);
    CHECK_EQ(harness::runCodesign(
                 {"-v", "--strict", "--ignore-resources", app}).exitCode, 0);
    REQUIRE(std::remove(link.c_str()) == 0);
  }
}

TEST("strict symlinks into nested code and into the outer bundle") {
  // Measured with Apple's codesign on macOS 26.0: links to files of
  // nested code are valid; a link of nested code into the bundle that
  // contains it is valid with --deep from that bundle, if its rules
  // include the destination. Xcode.app has such links in
  // Contents/Developer/usr/bin and Instruments.app.
  const std::string app = harness::makeMacApp();
  const std::string dir = app + "/Contents/Resources/";
  REQUIRE(ut::makeSymlink("../Frameworks/Lib.framework/Resources/Info.plist",
                          dir + "nested"));
  REQUIRE(ut::makeSymlink("../Frameworks/Lib.framework/Lib",
                          dir + "nested-code"));
  const std::string inner = app + "/Contents/Helpers/Inner.app/Contents";
  harness::writeInfoPlist(inner + "/Info.plist", "com.example.inner",
                          "Inner");
  const std::string fixture = harness::copyMachO("arm64-exe");
  REQUIRE(ut::makeDirs(inner + "/MacOS"));
  REQUIRE(!rename(fixture.c_str(), (inner + "/MacOS/Inner").c_str()));
  REQUIRE(ut::makeDirs(inner + "/Resources"));
  REQUIRE(ut::makeSymlink("../../../../Resources/a.txt",
                          inner + "/Resources/outer"));
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);

  ut::RunResult result =
      harness::runCodesign({"-v", "--deep", "--strict", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");

  // Alone, the inner app has a link out of the bundle.
  const std::string innerApp = app + "/Contents/Helpers/Inner.app";
  result = harness::runCodesign({"-vv", "--strict", innerApp});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err,
           innerApp + ": invalid destination for symbolic link in bundle\n");
  CHECK_EQ(result.out, "file modified: " + util::getRealPath(inner) +
                           "/Resources/outer\n");

  // The outer Info.plist is omitted by the rules of the outer bundle.
  REQUIRE(ut::makeSymlink("../../../../Info.plist",
                          inner + "/Resources/outer-info"));
  REQUIRE(harness::runCodesign({"-f", "-s", "-", "--deep", app}).exitCode ==
          0);
  result = harness::runCodesign({"-vv", "--deep", "--strict", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": invalid destination for symbolic link in "
                             "bundle\nIn subcomponent: " +
                           util::getRealPath(innerApp) + "\n");
  CHECK_EQ(result.out, "file modified: " + util::getRealPath(inner) +
                           "/Resources/outer-info\n");
}

TEST("the main executable stands for its bundle") {
  // Apple's codesign on macOS 26 verifies and shows the main executable
  // of a bundle as the bundle (DiskRep::bestGuess() in
  // libsecurity_codesigning): Contents/MacOS/<name>, Versions/A/<name>
  // and the executable of a shallow bundle. Other code in the bundle stays
  // a Mach-O file.
  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  const std::string main = app + "/Contents/MacOS/App";
  const std::string lib =
      app + "/Contents/Frameworks/Lib.framework/Versions/A/Lib";

  for (const std::string &path : {main, lib}) {
    ut::Context context(path);
    ut::RunResult result = harness::runCodesign({"-vv", path});
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                             ": satisfies its Designated Requirement\n");
    result = harness::runCodesign({"-dvvv", path});
    CHECK_EQ(result.exitCode, 0);
    CHECK_CONTAINS(result.err, "bundle with Mach-O thin (arm64)\n");
    CHECK_CONTAINS(result.err, "Sealed Resources version=2 rules=13");
  }

  const std::string helper = app + "/Contents/MacOS/helper";
  ut::RunResult result = harness::runCodesign({"-dvvv", helper});
  CHECK_CONTAINS(result.err, "Format=Mach-O thin (x86_64)\n");

  const std::string mobile = harness::makeShallowApp();
  REQUIRE(harness::runCodesign({"-s", "-", mobile}).exitCode == 0);
  result = harness::runCodesign({"-v", mobile + "/Mobile"});
  CHECK_EQ(result.exitCode, 0);
  result = harness::runCodesign({"-dvvv", mobile + "/Mobile"});
  CHECK_CONTAINS(result.err, "bundle with Mach-O thin (arm64)\n");
}

TEST("a main executable copied out of its bundle") {
  // Apple's codesign on macOS 26, for framework executables of Xcode 27.3
  // copied without their bundle: the bound Info.plist is missing, and
  // there are no resources to show.
  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  std::string data;
  REQUIRE(ut::readFile(app + "/Contents/MacOS/App", data));
  const std::string path = ut::tmpDir() + "/App";
  REQUIRE(ut::writeFile(path, data, 0755));

  ut::RunResult result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": invalid Info.plist (plist or signature "
                              "have been modified)\nIn architecture: arm64\n");
  result = harness::runCodesign({"-dvvv", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, "Format=Mach-O thin (arm64)\n");
  CHECK_CONTAINS(result.err, "Info.plist=not bound\n");
  CHECK_CONTAINS(result.err, "Sealed Resources=none\n");
}

TEST("a framework shows its executable in Versions/Current") {
  // As Apple's codesign on macOS 26 shows the frameworks of Xcode 27.3.
  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  const std::string lib = app + "/Contents/Frameworks/Lib.framework";
  const std::string real = util::getRealPath(lib);

  for (const std::vector<std::string> &args :
       {std::vector<std::string>({"-dvvv", lib}),
        std::vector<std::string>({"-d", "-r-", lib})}) {
    ut::Context context(args[0] + " " + args[1]);
    ut::RunResult result = harness::runCodesign(args);
    CHECK_EQ(result.exitCode, 0);
    CHECK_CONTAINS(result.err,
                   "Executable=" + real + "/Versions/Current/Lib\n");
  }

  ut::RunResult result =
      harness::runCodesign({"-dv", "--bundle-version", "A", lib});
  CHECK_CONTAINS(result.err, "Executable=" + real + "/Versions/A/Lib\n");
}

TEST("a versioned framework with Info.plist in the version directory") {
  // The layout of IOKit.framework in the iOS simulator runtime of Xcode
  // 12.5.1: Versions/A/Info.plist, no Resources/. Apple's codesign on
  // macOS 26.0 verified and signed it; its default rules then have "./"
  // where they have "Resources/" for other frameworks.
  const std::string lib = ut::tmpDir() + "/Kit.framework";
  const std::string version = lib + "/Versions/A";
  harness::writeInfoPlist(version + "/Info.plist", "com.example.kit", "Kit");
  const std::string fixture = harness::copyMachO("arm64-dylib");
  REQUIRE(!rename(fixture.c_str(), (version + "/Kit").c_str()));
  REQUIRE(ut::makeSymlink("A", lib + "/Versions/Current"));
  REQUIRE(ut::makeSymlink("Versions/Current/Kit", lib + "/Kit"));
  REQUIRE(ut::writeFile(version + "/data.txt", "data"));

  // A file in the version directory is code, as with Apple's codesign.
  ut::RunResult result = harness::runCodesign({"-s", "-", lib});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "code object is not signed at all\n"
                             "In subcomponent: ");
  REQUIRE(!remove((version + "/data.txt").c_str()));
  REQUIRE(ut::writeFile(version + "/d/data.txt", "data"));

  result = harness::runCodesign({"-s", "-", lib});
  CHECK_EQ(result.exitCode, 0);
  const harness::BundleCheck check = harness::checkBundle(
      version, version + "/Kit", version + "/Info.plist");
  CHECK_EQ(check.errors, "");
  CHECK_EQ(check.files2, "d/data.txt");

  std::string resources;
  REQUIRE(ut::readFile(version + "/_CodeSignature/CodeResources",
                       resources));
  for (const char *rule :
       {"<key>^./</key>", "<key>^./.*\\.lproj/</key>",
        "<key>^./.*\\.lproj/locversion.plist$</key>",
        "<key>^./Base\\.lproj/</key>"}) {
    ut::Context context(rule);
    CHECK_CONTAINS(resources, rule);
  }
  CHECK_NOT_CONTAINS(resources, "Resources/");

  result = harness::runCodesign({"-v", "--strict", lib});
  CHECK_EQ(result.exitCode, 0);
  result = harness::runCodesign({"-dvvv", lib});
  CHECK_CONTAINS(result.err, "Info.plist entries=2\n");
}

TEST("a shallow bundle with a Resources directory") {
  // CFBundle reads such a bundle as one with Resources/Info.plist, and
  // Apple's codesign on macOS 26.0 signed it with the rules of a macOS
  // bundle and without binding the Info.plist at the top.
  const std::string lib = ut::tmpDir() + "/Kit.framework";
  harness::writeInfoPlist(lib + "/Info.plist", "com.example.kit", "Kit");
  const std::string fixture = harness::copyMachO("arm64-dylib");
  REQUIRE(!rename(fixture.c_str(), (lib + "/Kit").c_str()));
  REQUIRE(ut::writeFile(lib + "/Resources/r.txt", "r"));
  REQUIRE(harness::runCodesign({"-s", "-", lib}).exitCode == 0);

  std::string resources;
  REQUIRE(ut::readFile(lib + "/_CodeSignature/CodeResources", resources));
  CHECK_CONTAINS(resources, "<key>^Resources/.*\\.lproj/</key>");
  CHECK_CONTAINS(resources, "<key>^[^/]+$</key>");
  ut::RunResult result = harness::runCodesign({"-dvvv", lib});
  CHECK_CONTAINS(result.err, "Info.plist=not bound\n");
  CHECK_CONTAINS(result.err, "Sealed Resources version=2 rules=13 files=1\n");
  CHECK_EQ(harness::runCodesign({"-v", lib}).exitCode, 0);
}

TEST("weak resource rules are refused unless --no-strict") {
  // As IOKit.framework of the iOS simulator runtime of Xcode 12.5.1: a
  // signature with the rules of a shallow bundle, in a versioned
  // framework. Apple's codesign on macOS 26.0 refused it with -v and every
  // --strict option, and accepted it with --no-strict.
  const std::string lib = ut::tmpDir() + "/Kit.framework";
  const std::string shallow = ut::tmpDir() + "/A";
  harness::writeInfoPlist(shallow + "/Info.plist", "com.example.kit", "Kit");
  const std::string fixture = harness::copyMachO("arm64-dylib");
  REQUIRE(!rename(fixture.c_str(), (shallow + "/Kit").c_str()));
  REQUIRE(harness::runCodesign({"-s", "-", shallow}).exitCode == 0);
  REQUIRE(ut::makeDirs(lib + "/Versions"));
  REQUIRE(!rename(shallow.c_str(), (lib + "/Versions/A").c_str()));
  REQUIRE(ut::makeSymlink("A", lib + "/Versions/Current"));

  for (const char *flag : {"-v", "--strict", "--strict=symlinks"}) {
    ut::Context context(flag);
    ut::RunResult result = harness::runCodesign({"-v", flag, lib});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, lib + ": resource envelope is obsolete (custom omit "
                               "rules)\n");
  }

  CHECK_EQ(harness::runCodesign({"-v", "--no-strict", lib}).exitCode, 0);
}

TEST("a broken symbolic link with --strict=sideband") {
  // Apple's codesign on macOS 26.0 reads the attributes of the
  // destination, so a broken link ends the check; --strict=symlinks alone
  // reports the destination, --no-strict nothing.
  const std::string app = harness::makeMacApp();
  REQUIRE(ut::makeSymlink("missing", app + "/Contents/Resources/broken"));
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);

  for (const char *flag : {"--strict", "--strict=sideband"}) {
    ut::Context context(flag);
    ut::RunResult result = harness::runCodesign({"-v", flag, app});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, app + ": No such file or directory\n"
                             "In symbolic link: " + app +
                             "/Contents/Resources/broken\n");
  }

  ut::RunResult result =
      harness::runCodesign({"-v", "--strict=symlinks", app});
  CHECK_EQ(result.err,
           app + ": invalid destination for symbolic link in bundle\n");
  CHECK_EQ(harness::runCodesign({"-v", app}).exitCode, 0);
}

TEST("unknown strict options are rejected") {
  const auto result = harness::runCodesign({"-v", "--strict=unknown", "x"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "invalid strict option - unknown\n");
}

#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
namespace {

void addAttribute(const std::string &path, const std::string &name) {
  const char data[32] = "TEST";
#ifdef __APPLE__
  const int result = setxattr(path.c_str(), name.c_str(), data, sizeof(data),
                              0, 0);
#elif defined(__linux__)
  const int result = setxattr(path.c_str(), ("user." + name).c_str(), data,
                              sizeof(data), 0);
#else
  const ssize_t result = extattr_set_file(path.c_str(), EXTATTR_NAMESPACE_USER,
                                          name.c_str(), data, sizeof(data));
#endif
  if (result < 0 && errno == ENOTSUP)
    SKIP("no extended attributes on the test filesystem");

  REQUIRE(result >= 0);
}

} // namespace

TEST("sideband checks and strips disallowed attributes on resources") {
  const std::string app = harness::makeMacApp();
  const std::string file = app + "/Contents/Resources/a.txt";
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  addAttribute(file, "com.apple.FinderInfo");
  addAttribute(file, "com.apple.ResourceFork");
  addAttribute(file, "org.example.keep");
  CHECK_EQ(harness::runCodesign({"-fs", "-", "--dryrun", app}).exitCode, 1);
  CHECK_EQ(harness::runCodesign(
               {"-fs", "-", "--dryrun", "--strip-disallowed-xattrs", app})
               .exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", app}).exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", "--strict=symlinks", app}).exitCode,
           0);
  CHECK_EQ(harness::runCodesign({"-v", "--strict", "--ignore-resources", app})
               .exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", "--strict", "--no-strict", app})
               .exitCode, 0);

  for (const char *flag : {"--strict=sideband", "--strict", "--strict=all"}) {
    const auto result = harness::runCodesign({"-v", flag, app});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, app + ": resource fork, Finder information, or "
                               "similar detritus not allowed\n");
  }

  CHECK_EQ(harness::runCodesign({"-fs", "-", app}).exitCode, 1);
  REQUIRE(harness::runCodesign({"-fs", "-", "--strip-disallowed-xattrs", app})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", "--strict=sideband", app}).exitCode,
           0);
  addAttribute(app + "/Contents/MacOS/App", "com.apple.ResourceFork");
  CHECK_EQ(harness::runCodesign({"-v", "--strict", "--ignore-resources", app})
               .exitCode, 1);
#ifdef __APPLE__
  CHECK_EQ(getxattr(file.c_str(), "org.example.keep", nullptr, 0, 0, 0), 32);
#elif defined(__linux__)
  CHECK_EQ(getxattr(file.c_str(), "user.org.example.keep", nullptr, 0), 32);
#else
  CHECK_EQ(extattr_get_file(file.c_str(), EXTATTR_NAMESPACE_USER,
                            "org.example.keep", nullptr, 0), 32);
#endif
}

TEST("signed files keep the other extended attributes") {
  const std::string app = harness::makeMacApp();
  const std::string code = app + "/Contents/MacOS/App";
  const std::string helper = app + "/Contents/MacOS/helper";
  const std::string file = harness::copyMachO("arm64-exe", "tool");
  addAttribute(code, "com.apple.ResourceFork");

  for (const std::string &path : {code, helper, file})
    addAttribute(path, "org.example.keep");

  REQUIRE(harness::runCodesign({"-s", "-", "--deep",
                                "--strip-disallowed-xattrs", app})
              .exitCode == 0);
  REQUIRE(harness::runCodesign({"-s", "-", file}).exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", "--strict", "--deep", app}).exitCode,
           0);

  for (const std::string &path : {code, helper, file}) {
#ifdef __APPLE__
    CHECK_EQ(getxattr(path.c_str(), "org.example.keep", nullptr, 0, 0, 0), 32);
#elif defined(__linux__)
    CHECK_EQ(getxattr(path.c_str(), "user.org.example.keep", nullptr, 0), 32);
#else
    CHECK_EQ(extattr_get_file(path.c_str(), EXTATTR_NAMESPACE_USER,
                              "org.example.keep", nullptr, 0), 32);
#endif
  }
}

TEST("-v names the attribute and the file that --strict refuses") {
  const std::string app = harness::makeMacApp();
  const std::string file = app + "/Contents/Resources/a.txt";
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  addAttribute(file, "com.apple.ResourceFork");
#ifdef __linux__
  const std::string name = "user.com.apple.ResourceFork";
#else
  const std::string name = "com.apple.ResourceFork";
#endif
  const std::string message =
      app + ": resource fork, Finder information, or similar detritus not "
            "allowed\n";
  const std::string detail = "file with invalid attached data: Disallowed "
                             "xattr " +
                             name + " found on " + util::getRealPath(file) +
                             "\n";

  ut::RunResult result = harness::runCodesign({"-vv", "--strict", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, message + detail);
  CHECK_EQ(harness::runCodesign({"-v", "--strict", app}).err, message);

  result = harness::runCodesign({"-fs", "-", "-v", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, message + detail);
  CHECK_NOT_CONTAINS(harness::runCodesign({"-fs", "-", app}).err, detail);
}

TEST("a failed attribute removal restores files and resource forks") {
  const std::string app = harness::makeMacApp();
  const std::string file = app + "/Contents/Resources/a.txt";
  const std::string code = app + "/Contents/MacOS/App";
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  addAttribute(file, "com.apple.ResourceFork");

  bundle::Changes changes;
  bundle::Sideband strip(bundle::STRIP_XATTRS);
  strip.pending = &changes.attributes;
  std::string error;
  REQUIRE(bundle::checkSideband(file, strip, error));
  REQUIRE(changes.attributes.size() == 1);
  const auto original = changes.attributes.front();
  changes.attributes.push_back({file + ".missing", original.name, {}});
  changes.write(code, util::toBytes("replacement"));
  CHECK(!changes.apply(error));
  CHECK_CONTAINS(error, ".missing");
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);

  changes.attributes.clear();
  REQUIRE(bundle::checkSideband(file, strip, error));
  REQUIRE(changes.attributes.size() == 1);
  CHECK(changes.attributes.front().value == original.value);
}

TEST("sideband checks a standalone executable") {
  const std::string file = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-fs", "-", file}).exitCode == 0);
  addAttribute(file, "com.apple.ResourceFork");
  CHECK_EQ(harness::runCodesign({"-v", "--strict=sideband", file}).exitCode,
           1);
  CHECK_EQ(harness::runCodesign({"-fs", "-", file}).exitCode, 1);
  REQUIRE(harness::runCodesign({"-fs", "-", "--strip-disallowed-xattrs", file})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", "--strict", file}).exitCode, 0);
}
#endif

TEST("file-list appends the outer bundle signature for sign and display") {
  const std::string app = harness::makeMacApp();
  const std::string list = ut::tmpDir() + "/list";
  const std::string dir = util::getRealPath(app) + "/Contents/";
  const std::string paths = dir + "MacOS/App\n" +
                            dir + "_CodeSignature/CodeResources\n";
  REQUIRE(ut::writeFile(list, "first\n"));
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", "--file-list", list, app})
              .exitCode == 0);
  REQUIRE(harness::runCodesign({"-d", "--file-list", list, app}).exitCode ==
          0);
  std::string text;
  REQUIRE(ut::readFile(list, text));
  CHECK_EQ(text, "first\n" + paths + paths);
  CHECK_EQ(harness::runCodesign({"-d", "--file-list", "-", app}).out, paths);
  CHECK_EQ(harness::runCodesign(
               {"-d", "--file-list", "-", dir + "MacOS/App"}).out, paths);
  CHECK_EQ(harness::runCodesign(
               {"-fs", "-", "--dryrun", "--file-list", "-", app}).out,
           paths);
}

TEST("a bundle dry run checks nested code and leaves the bundle intact") {
  const std::string app = harness::makeMacApp();
  const std::string dir = app + "/Contents/";
  const std::string main = dir + "MacOS/App";
  const std::string helper = dir + "MacOS/helper";
  const std::string resources = dir + "_CodeSignature/CodeResources";
  std::string original, data;
  REQUIRE(ut::readFile(helper, original));
  auto result = harness::runCodesign({"-s", "-", "--dryrun", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "In subcomponent:");
  result = harness::runCodesign({"-s", "-", "--deep", "--dryrun", app});
  CHECK_EQ(result.exitCode, 1);
  REQUIRE(ut::readFile(helper, data));
  CHECK_EQ(data, original);
  CHECK(!ut::pathExists(dir + "_CodeSignature"));

  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  result = harness::runCodesign({"-s", "-", "--dryrun", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "is already signed");
  std::string code, seal;
  REQUIRE(ut::readFile(main, code));
  REQUIRE(ut::readFile(helper, original));
  REQUIRE(ut::readFile(resources, seal));
  REQUIRE(ut::writeFile(dir + "Resources/a.txt", "modified"));
  result = harness::runCodesign(
      {"-fs", "-", "-i", "test.new", "--deep", "--dryrun", app});
  REQUIRE(result.exitCode == 0);
  REQUIRE(ut::readFile(main, data));
  CHECK(data == code);
  REQUIRE(ut::readFile(helper, data));
  CHECK(data == original);
  REQUIRE(ut::readFile(resources, data));
  CHECK(data == seal);

  const std::string output = ut::tmpDir() + "/app.sig";
  REQUIRE(harness::runCodesign({"-s", "-", "-D", output, "--dryrun", app})
              .exitCode == 0);
  CHECK(!ut::pathExists(output));
}

TEST("file-list and dry runs for a resource bundle") {
  const std::string app = ut::tmpDir() + "/Resources.bundle";
  const std::string dir = app + "/Contents/";
  REQUIRE(ut::makeDirs(dir + "Resources"));
  REQUIRE(ut::writeFile(dir + "Info.plist",
                        "<plist><dict><key>CFBundleIdentifier</key>"
                        "<string>test.resources</string></dict></plist>"));
  REQUIRE(harness::runCodesign({"-s", "-", "--dryrun", app}).exitCode == 0);
  CHECK(!ut::pathExists(dir + "_CodeSignature"));
  const auto result =
      harness::runCodesign({"-s", "-", "--file-list", "-", app});
  REQUIRE(result.exitCode == 0);
  const std::string root = util::getRealPath(app) + "/Contents/";
  const std::string sig = root + "_CodeSignature/";
  CHECK_EQ(result.out, root + "Info.plist\n" + sig + "CodeDirectory\n" +
                           sig + "CodeSignature\n" + sig + "CodeResources\n");
  CHECK_EQ(harness::runCodesign({"-d", "--file-list", "-", app}).out,
           result.out);
}

TEST("a late write failure rolls back nested code and its resource seals") {
  const std::string app = harness::makeMacApp();
  const std::string dir = app + "/Contents/";
  const std::string helper = dir + "MacOS/helper";
  const std::string lib = dir + "Frameworks/Lib.framework/Versions/A/";
  const std::string seal = dir + "_CodeSignature/CodeResources";
  const std::string saved = ut::tmpDir() + "/seal";
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  std::string oldHelper, oldLib, oldResources, data;
  REQUIRE(ut::readFile(helper, oldHelper));
  REQUIRE(ut::readFile(lib + "Lib", oldLib));
  REQUIRE(ut::readFile(lib + "_CodeSignature/CodeResources", oldResources));

  // A directory cannot be replaced with a file, even as root. The outer
  // resource seal is installed after the nested components.
  REQUIRE(rename(seal.c_str(), saved.c_str()) == 0);
  REQUIRE(ut::makeDirs(seal));
  const auto result = harness::runCodesign(
      {"-fs", "-", "--deep", "-i", "test.new", "--digest-algorithm=sha1,sha1",
       "--no-strict", app});
  REQUIRE(result.exitCode == 1);
  CHECK_CONTAINS(result.err, "CodeResources: not a regular file");
  REQUIRE(ut::readFile(helper, data));
  CHECK(data == oldHelper);
  REQUIRE(ut::readFile(lib + "Lib", data));
  CHECK(data == oldLib);
  REQUIRE(ut::readFile(lib + "_CodeSignature/CodeResources", data));
  CHECK(data == oldResources);
  REQUIRE(util::isDirectory(seal));
  REQUIRE(util::removeTree(seal));
  REQUIRE(rename(saved.c_str(), seal.c_str()) == 0);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);
}

TEST("failed first signing removes new nested signature directories") {
  const std::string app = harness::makeMacApp();
  const std::string dir = app + "/Contents/";
  const std::string lib = dir + "Frameworks/Lib.framework/Versions/A/";
  const std::string seal = dir + "_CodeSignature/CodeResources";
  REQUIRE(ut::makeDirs(seal));
  std::string before, after;
  REQUIRE(ut::readFile(lib + "Lib", before));
  const auto result =
      harness::runCodesign({"-s", "-", "--deep", "--no-strict", app});
  REQUIRE(result.exitCode == 1);
  CHECK_CONTAINS(result.err, "CodeResources: not a regular file");
  CHECK(!ut::pathExists(lib + "_CodeSignature"));
  REQUIRE(ut::readFile(lib + "Lib", after));
  CHECK(before == after);
  CHECK(util::isDirectory(seal));
}

TEST("signing the main executable signs its app") {
  const std::string app = harness::makeMacApp();
  const std::string main = app + "/Contents/MacOS/App";
  const std::string seal = app + "/Contents/_CodeSignature/CodeResources";
  const auto result = harness::runCodesign(
      {"-s", "-", "--deep", "--file-list", "-", main});
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(result.out,
           util::getRealPath(main) + "\n" + util::getRealPath(seal) + "\n");
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);

  const auto existing = harness::runCodesign({"-s", "-", main});
  CHECK_EQ(existing.exitCode, 1);
  CHECK_CONTAINS(existing.err, main + ": is already signed");

  REQUIRE(ut::writeFile(app + "/Contents/Resources/a.txt", "modified"));
  REQUIRE(harness::runCodesign({"-fs", "-", "--dryrun", main}).exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 1);
  REQUIRE(harness::runCodesign({"-fs", "-", main}).exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);
}

TEST("signing a helper in an app signs only the helper") {
  const std::string app = harness::makeMacApp();
  const std::string helper = app + "/Contents/MacOS/helper";
  const auto result =
      harness::runCodesign({"-s", "-", "--file-list", "-", helper});
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(result.out, util::getRealPath(helper) + "\n");
  CHECK_EQ(harness::runCodesign({"-v", helper}).exitCode, 0);
  CHECK(!ut::pathExists(app + "/Contents/_CodeSignature"));
}

TEST("a symlink to a shallow app's main executable signs its app") {
  const std::string app = harness::makeShallowApp();
  const std::string main = app + "/Mobile";
  const std::string link = ut::tmpDir() + "/launcher";
  REQUIRE(ut::makeSymlink(main, link));

  const auto result =
      harness::runCodesign({"-s", "-", "--file-list", "-", link});
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(result.out,
           util::getRealPath(main) + "\n" +
               util::getRealPath(app + "/_CodeSignature/CodeResources") + "\n");
  CHECK_EQ(harness::runCodesign({"-v", app}).exitCode, 0);
}

TEST("signing an explicit framework executable selects its version") {
  const std::string app = harness::makeMacApp();
  const std::string framework = app + "/Contents/Frameworks/Lib.framework";
  const std::string main = framework + "/Versions/A/Lib";
  const std::string seal =
      framework + "/Versions/A/_CodeSignature/CodeResources";
  const auto explicitVersion =
      harness::runCodesign({"-s", "-", "--bundle-version=A", main});
  CHECK_EQ(explicitVersion.exitCode, 1);
  CHECK_EQ(explicitVersion.err, main + ": cannot find code object on disk\n");

  const auto result =
      harness::runCodesign({"-s", "-", "--file-list", "-", main});
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(result.out,
           util::getRealPath(main) + "\n" + util::getRealPath(seal) + "\n");
  CHECK_EQ(harness::runCodesign({"-v", framework}).exitCode, 0);
}

TEST("a malformed app plist rejects its expected main executable") {
  const std::string app = harness::makeMacApp();
  const std::string main = app + "/Contents/MacOS/App";
  REQUIRE(ut::writeFile(app + "/Contents/Info.plist", "invalid plist"));
  const auto result = harness::runCodesign({"-s", "-", main});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err,
           main + ": bundle format unrecognized, invalid, or unsuitable\n");
  CHECK(!ut::pathExists(app + "/Contents/_CodeSignature"));
}

TEST("a macOS app main executable without CFBundleExecutable") {
  for (const bool hasInfo : {false, true}) {
    const std::string app = harness::makeMacApp();
    const std::string main = app + "/Contents/MacOS/App";
    const std::string info = app + "/Contents/Info.plist";
    if (hasInfo) {
      REQUIRE(ut::writeFile(info, "<plist><dict><key>CFBundleIdentifier</key>"
                                  "<string>test.app</string></dict></plist>"));
    } else {
      REQUIRE(std::remove(info.c_str()) == 0);
    }
    REQUIRE(harness::runCodesign({"-s", "-", "--deep", main}).exitCode == 0);
    CHECK(ut::pathExists(app + "/Contents/_CodeSignature/CodeResources"));
    CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);
    REQUIRE(util::removeTree(app));
  }
}

TEST("a shallow bundle without Info.plist must be named as a directory") {
  const std::string app = ut::tmpDir() + "/Bare.app";
  REQUIRE(ut::makeDirs(app));
  const std::string source = harness::copyMachO("arm64-exe");
  const std::string main = app + "/Bare";
  REQUIRE(rename(source.c_str(), main.c_str()) == 0);
  REQUIRE(harness::runCodesign({"-s", "-", main}).exitCode == 0);
  CHECK(!ut::pathExists(app + "/_CodeSignature"));
  REQUIRE(harness::runCodesign({"-fs", "-", app}).exitCode == 0);
  CHECK(ut::pathExists(app + "/_CodeSignature/CodeResources"));
  CHECK_EQ(harness::runCodesign({"-v", app}).exitCode, 0);
}

TEST("removing a bound Info.plist invalidates the signature") {
  const std::string app = harness::makeMacApp();
  const std::string info = app + "/Contents/Info.plist";
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  REQUIRE(std::remove(info.c_str()) == 0);
  CHECK_EQ(harness::runCodesign({"-v", app}).exitCode, 1);
}

TEST("a different CFBundleExecutable does not select the app") {
  const std::string app = harness::makeMacApp();
  const std::string main = app + "/Contents/MacOS/App";
  REQUIRE(ut::writeFile(app + "/Contents/Info.plist",
                        "<plist><dict><key>CFBundleExecutable</key>"
                        "<string>Other</string></dict></plist>"));
  REQUIRE(harness::runCodesign({"-s", "-", main}).exitCode == 0);
  CHECK(!ut::pathExists(app + "/Contents/_CodeSignature"));
}

TEST("the identifier of a bundle without CFBundleIdentifier") {
  struct Case {
    const char *keys;
    const char *prefix;
    const char *identifier; // followed by "-" and the UUID if 'unique'
    bool unique;
  };

  const Case cases[] = {
      {"<key>CFBundleName</key><string>My.Name</string>", "p.", "My.Name",
       false},
      {"<key>CFBundleName</key><string>A B</string>", "p.", "p.A B", false},
      {"<key>CFBundleName</key><string>Name</string>", "", "Name", false},
      {"<key>CFBundleName</key><string></string>", "", "N9-1", true},
      {"", "", "N9-1", true},
      {"", "com.example.", "com.example.N9-1", false},
      {"<key>CFBundleIdentifier</key><string></string>"
       "<key>CFBundleName</key><string>My.Name</string>",
       "", "N9-1", true},
  };

  for (const Case &c : cases) {
    ut::Context context(std::string(c.keys) + " " + c.prefix);
    const std::string app = ut::tmpDir() + "/N9-1.2.app";
    REQUIRE(ut::writeFile(
        app + "/Contents/Info.plist",
        std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                    "<plist version=\"1.0\"><dict>"
                    "<key>CFBundleExecutable</key><string>main</string>") +
            c.keys + "</dict></plist>\n"));
    const std::string main = app + "/Contents/MacOS/main";
    REQUIRE(ut::writeFile(main, "")); // makes the directories
    REQUIRE(rename(harness::copyMachO("arm64-exe", "main").c_str(),
                   main.c_str()) == 0);
    ut::RunResult result = harness::runCodesign(
        {"-f", "-v", "-s", "-", "--prefix", c.prefix, app});
    CHECK_EQ(result.exitCode, 0);
    result = harness::runCodesign({"-dv", app});

    if (c.unique)
      CHECK_CONTAINS(result.err, std::string("\nIdentifier=") + c.identifier +
                                     "-55554944");
    else
      CHECK_CONTAINS(result.err,
                     std::string("\nIdentifier=") + c.identifier + "\n");
  }
}

TEST("--prefix applies to a CFBundleIdentifier without a dot") {
  // As Apple's codesign on macOS 27.3, which adds no identification to it.
  const struct {
    const char *declared, *prefix, *identifier;
  } cases[] = {{"plain", "com.ex.", "com.ex.plain"},
               {"my.app", "com.ex.", "my.app"},
               {"plain", "", "plain"}};

  const std::string app = harness::makeMacApp();

  for (const auto &c : cases) {
    ut::Context context(std::string(c.declared) + " " + c.prefix);
    harness::writeInfoPlist(app + "/Contents/Info.plist", c.declared, "App");
    ut::RunResult result = harness::runCodesign(
        {"-f", "-v", "-s", "-", "--deep", "--prefix", c.prefix, app});
    CHECK_EQ(result.exitCode, 0);
    CHECK_CONTAINS(result.err, "[" + std::string(c.identifier) + "]\n");
    result = harness::runCodesign({"-dv", app});
    CHECK_CONTAINS(result.err,
                   "\nIdentifier=" + std::string(c.identifier) + "\n");
  }
}

TEST("--preserve-metadata=identifier keeps that of a bundle") {
  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", "-i", "old.name", app})
              .exitCode == 0);
  const ut::RunResult result = harness::runCodesign(
      {"-f", "-v", "-s", "-", "--preserve-metadata=identifier", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, "[old.name]\n");
  CHECK_CONTAINS(harness::runCodesign({"-dv", app}).err,
                 "\nIdentifier=old.name\n");
}

TEST("links in a localization are optional") {
  const std::string app = harness::makeMacApp();
  const std::string lproj = app + "/Contents/Resources/de.lproj";
  REQUIRE(ut::writeFile(lproj + "/x.strings", "\"a\" = \"b\";\n"));
  REQUIRE(ut::makeSymlink("x.strings", lproj + "/y.strings"));
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  REQUIRE(remove((lproj + "/y.strings").c_str()) == 0);
  REQUIRE(remove((lproj + "/x.strings").c_str()) == 0);
  REQUIRE(rmdir(lproj.c_str()) == 0);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);
}

TEST("a file name that is not UTF-8 is not sealed") {
  const std::string app = harness::makeMacApp();
  const std::string name = app + "/Contents/Resources/a\xff.txt";

  if (FILE *file = fopen(name.c_str(), "w"))
    fclose(file);
  else
    SKIP("the filesystem takes only UTF-8 names");

  const ut::RunResult result =
      harness::runCodesign({"-s", "-", "--deep", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "/Contents/Resources/a\xff.txt: the file name is "
                             "not UTF-8");
  CHECK(!ut::pathExists(app + "/Contents/_CodeSignature/CodeResources"));
}

TEST("a link whose target is not UTF-8 is not sealed") {
  const std::string app = harness::makeMacApp();

  if (!ut::makeSymlink("a\xff.txt", app + "/Contents/Resources/bad"))
    SKIP("the filesystem takes only UTF-8 names");

  const ut::RunResult result =
      harness::runCodesign({"-s", "-", "--deep", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "/Contents/Resources/bad: the target of the "
                             "link is not UTF-8");
  CHECK(!ut::pathExists(app + "/Contents/_CodeSignature/CodeResources"));
}

// As Apple's codesign on macOS 26, also with --dryrun and --no-strict.
TEST("--remove-signature with a directory or link in _CodeSignature") {
  for (const bool link : {false, true}) {
    ut::Context context(link ? "link" : "directory");
    const std::string app = harness::makeMacApp();
    REQUIRE(harness::runCodesign({"-f", "-s", "-", "--deep", app}).exitCode ==
            0);
    const std::string item = app + "/Contents/_CodeSignature/extra";

    if (link)
      REQUIRE(ut::makeSymlink("CodeResources", item));
    else
      REQUIRE(ut::writeFile(item + "/file", ""));

    util::Bytes before, after;
    REQUIRE(util::readRegularFile(app + "/Contents/MacOS/App", before));

    for (const std::string option : {"--dryrun", "--no-strict"}) {
      const ut::RunResult result =
          harness::runCodesign({"--remove-signature", option, app});
      CHECK_EQ(result.exitCode, 1);
      CHECK_EQ(result.err,
               app + ": unsealed contents present in the bundle root\n");
    }

    REQUIRE(util::readRegularFile(app + "/Contents/MacOS/App", after));
    CHECK(before == after);
    CHECK(util::pathExists(app + "/Contents/_CodeSignature/CodeResources"));
    // makeMacApp() writes over the app in the next round.
    REQUIRE(!rename(app.c_str(), (app + (link ? ".2" : ".1")).c_str()));
  }
}

TEST("--strict takes an abbreviated name, but no list") {
  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);

  // A link out of the bundle fails only the check of symbolic links.
  REQUIRE(ut::makeSymlink("/tmp", app + "/Contents/Resources/outside"));
  REQUIRE(harness::runCodesign({"-fs", "-", app}).exitCode == 0);

  // Measured with Apple's codesign of macOS 27.
  for (const char *name : {"s", "sym", "symlinks", "a", "al", ""}) {
    ut::Context context(name);
    CHECK_EQ(harness::runCodesign(
                 {"-v", std::string("--strict=") + name, app}).exitCode,
             1);
  }

  for (const char *name : {"si", "side", "sideband", "n", "no", "none"}) {
    ut::Context context(name);
    CHECK_EQ(harness::runCodesign(
                 {"-v", std::string("--strict=") + name, app}).exitCode,
             0);
  }

  for (const char *list : {"symlinks,sideband", "symlinks,", ",",
                           "symlinksx", "ALL"}) {
    ut::Context context(list);
    const ut::RunResult result = harness::runCodesign(
        {"-v", std::string("--strict=") + list, app});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err,
             std::string("invalid strict option - ") + list + "\n");
  }
}

TEST("-d --deep lists the nested code, one level") {
  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  const std::string nested = "Nested=Frameworks/Lib.framework\n"
                             "Nested=MacOS/helper\n"
                             "Nested=PlugIns/Plugin.bundle\n";

  ut::RunResult result = harness::runCodesign({"-d", "--deep", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "Executable=" + util::getRealPath(app) +
                           "/Contents/MacOS/App\n" + nested);
  CHECK_CONTAINS(harness::runCodesign({"-dv", "--deep", app}).err,
                 " files=6\n" + nested + "Internal requirements count=");
  CHECK_NOT_CONTAINS(harness::runCodesign({"-dv", app}).err, "Nested=");
  CHECK_NOT_CONTAINS(
      harness::runCodesign({"-d", "--deep", app + "/Contents/MacOS/helper"})
          .err,
      "Nested=");
}
