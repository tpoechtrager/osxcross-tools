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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "sdk/path.h"

#include "test-framework/test.h"

TEST("isAppName takes what gen_sdk_package.sh takes") {
  CHECK(sdk::isAppName("Xcode.app"));
  CHECK(sdk::isAppName("Xcode-beta.app"));
  CHECK(sdk::isAppName("Xcode_27.3.app"));
  CHECK(sdk::isAppName("Xcode 27.app"));
  CHECK(!sdk::isAppName("Xcode"));
  CHECK(!sdk::isAppName("xcode.app"));
  CHECK(!sdk::isAppName("Xcode.app/Contents"));
  CHECK(!sdk::isAppName("Safari.app"));
  CHECK(!sdk::isAppName(".app"));
  CHECK(!sdk::isAppName(""));
}

TEST("isSafeFileName refuses what could leave the output directory") {
  CHECK(sdk::isSafeFileName("MacOSX10.4u.sdk"));
  CHECK(sdk::isSafeFileName("MacOSX10.6.pkg"));
  CHECK(sdk::isSafeFileName("..sdk"));
  CHECK(sdk::isSafeFileName("a..b"));
  CHECK(!sdk::isSafeFileName(""));
  CHECK(!sdk::isSafeFileName("."));
  CHECK(!sdk::isSafeFileName(".."));
  CHECK(!sdk::isSafeFileName("a/b"));
  CHECK(!sdk::isSafeFileName("/a"));
  CHECK(!sdk::isSafeFileName("MacOSX1\\..\\..\\outside.pkg"));
  CHECK(!sdk::isSafeFileName("C:evil"));
  CHECK(!sdk::isSafeFileName("a:stream"));
  CHECK(!sdk::isSafeFileName(std::string("a\0b", 3)));
}

TEST("isSdkPackageName takes the packages of SDKs of macOS, not patches") {
  CHECK(sdk::isSdkPackageName("MacOSX10.6.pkg"));
  CHECK(sdk::isSdkPackageName("MacOSX10.4.Universal.pkg"));
  CHECK(sdk::isSdkPackageName("MacOSX10.3.9.pkg"));
  CHECK(!sdk::isSdkPackageName("MacOSX10.6.Patch.pkg"));
  CHECK(!sdk::isSdkPackageName("MacOSXSupportPlugin.pkg"));
  CHECK(!sdk::isSdkPackageName("iPhoneSDK4_3.pkg"));
  CHECK(!sdk::isSdkPackageName("MacOSX10.6.dmg"));
  // A name that is a path on some system is not a package.
  CHECK(!sdk::isSdkPackageName("MacOSX10.6\\..\\x.pkg"));
  CHECK(!sdk::isSdkPackageName("MacOSX10.6:x.pkg"));
  CHECK(!sdk::isSdkPackageName("MacOSX10.6/x.pkg"));
  CHECK(!sdk::isSdkPackageName(std::string("MacOSX10.6\0.pkg", 15)));
  CHECK(!sdk::isSdkPackageName("MacOSX.pkg"));
  CHECK(!sdk::isSdkPackageName(""));
}

TEST("isSdkPackageArchive takes the archives of the SDK bundles of Xcode 1-2") {
  std::string name;
  CHECK(sdk::isSdkPackageArchive(
      "Packages/MacOSX10.4.Universal.pkg/Contents/Archive.pax.gz", name));
  CHECK_EQ(name, "MacOSX10.4.Universal.pkg");
  CHECK(sdk::isSdkPackageArchive(
      "Packages/Packages/MacOSX10.2.8.pkg/Contents/Archive.pax.gz", name));
  CHECK_EQ(name, "MacOSX10.2.8.pkg");

  for (const char *path :
       {"Packages/MacOSX10.6.pkg", "Packages/DevSDK.pkg/Contents/"
        "Archive.pax.gz", "Packages/MacOSX10.3.Patch.pkg/Contents/"
        "Archive.pax.gz", "Packages/MacOSX10.3.pkg/Contents/Archive.bom",
        "Packages/MacOSX10.3.pkg/Contents/Resources/Archive.pax.gz",
        "Packages/Packages/Packages/MacOSX10.3.pkg/Contents/Archive.pax.gz",
        "Other/MacOSX10.3.pkg/Contents/Archive.pax.gz",
        "Packages/MacOSX10.3.pkg/Archive.pax.gz", ""}) {
    ut::Context context(path);
    CHECK(!sdk::isSdkPackageArchive(path, name));
  }
}

TEST("stripDotSlash") {
  CHECK_EQ(sdk::stripDotSlash("./Xcode.app"), "Xcode.app");
  CHECK_EQ(sdk::stripDotSlash("."), "");
  CHECK_EQ(sdk::stripDotSlash("Xcode.app"), "Xcode.app");
  CHECK_EQ(sdk::stripDotSlash("./"), "");
  CHECK_EQ(sdk::stripDotSlash(".hidden"), ".hidden");
}

TEST("classify finds the entries of an SDK") {
  const std::string base =
      "./Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/"
      "SDKs/";
  sdk::Location l = sdk::classify(base + "MacOSX27.3.sdk/usr/include/stdio.h");
  CHECK_EQ(l.kind, sdk::Location::SDK_ENTRY);
  CHECK_EQ(l.app, "Xcode.app");
  CHECK_EQ(l.platform, "MacOSX");
  CHECK_EQ(l.sdk, "MacOSX27.3.sdk");
  CHECK_EQ(l.rest, "usr/include/stdio.h");

  l = sdk::classify(base + "MacOSX.sdk");
  CHECK_EQ(l.kind, sdk::Location::SDK_ENTRY);
  CHECK_EQ(l.sdk, "MacOSX.sdk");
  CHECK_EQ(l.rest, "");

  l = sdk::classify(base + "MacOSX.sdk/a");
  CHECK_EQ(l.rest, "a");

  // Without "./" and with another application and platform.
  l = sdk::classify("Xcode-beta.app/Contents/Developer/Platforms/"
                    "iPhoneSimulator.platform/Developer/SDKs/x.sdk/a/b c");
  CHECK_EQ(l.kind, sdk::Location::SDK_ENTRY);
  CHECK_EQ(l.app, "Xcode-beta.app");
  CHECK_EQ(l.platform, "iPhoneSimulator");
  CHECK_EQ(l.rest, "a/b c");
}

TEST("classify finds the entries of the toolchain") {
  const std::string base =
      "./Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain";
  sdk::Location l = sdk::classify(base + "/usr/share/man/man1/ls.1");
  CHECK_EQ(l.kind, sdk::Location::TOOLCHAIN);
  CHECK_EQ(l.app, "Xcode.app");
  CHECK_EQ(l.rest, "usr/share/man/man1/ls.1");

  l = sdk::classify(base);
  CHECK_EQ(l.kind, sdk::Location::TOOLCHAIN);
  CHECK_EQ(l.rest, "");

  CHECK_EQ(sdk::classify(base + "x/usr").kind, sdk::Location::OTHER);
  CHECK_EQ(sdk::classify("./Xcode.app/Contents/Developer/Toolchains/Other."
                         "xctoolchain/usr")
               .kind,
           sdk::Location::OTHER);
}

TEST("classify refuses everything else") {
  const char *paths[] = {
      ".",
      "./Xcode.app",
      "./Xcode.app/Contents",
      "./Xcode.app/Contents/Developer/usr/share/man/man1/ls.1",
      "./Xcode.app/Contents/Developer/Platforms",
      "./Xcode.app/Contents/Developer/Platforms/MacOSX.platform",
      "./Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs",
      "./Xcode.app/Contents/Developer/Platforms/MacOSX/Developer/SDKs/x.sdk/a",
      "./Xcode.app/Contents/Developer/Platforms/.platform/Developer/SDKs/x/a",
      "./Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Library/x/y",
      "./Safari.app/Contents/Developer/Platforms/MacOSX.platform/Developer/"
      "SDKs/x.sdk/a",
      "./Xcode.app/Contents/Resources/Platforms/MacOSX.platform/Developer/"
      "SDKs/x.sdk/a",
      "",
  };

  for (const char *path : paths) {
    ut::Context context(path);
    CHECK_EQ(sdk::classify(path).kind, sdk::Location::OTHER);
  }
}

TEST("the walk of a disk image goes only where SDKs and toolchain files are") {
  const char *const yes[] = {
      "", ".", "Xcode.app", "Xcode-beta.app", "Xcode.app/Contents",
      "Xcode.app/Contents/Developer", "Packages",
      "Packages/Packages", "Packages/MacOSX10.4.Universal.pkg",
      "Packages/MacOSX10.4.Universal.pkg/Contents",
      "Packages/Packages/MacOSX10.2.8.pkg",
      "Packages/Packages/MacOSX10.2.8.pkg/Contents",
      "Xcode.app/Contents/Developer/Platforms",
      "Xcode.app/Contents/Developer/Platforms/MacOSX.platform",
      "Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer",
      "Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs",
      "Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/"
      "MacOSX.sdk/usr/include",
      "Xcode.app/Contents/Developer/Toolchains",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/"
      "include",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/"
      "include/c++",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/"
      "include/c++/v1/ext",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/"
      "lib/c++/v1",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/"
      "share/man/man1"};
  const char *const no[] = {
      "Packages/DevSDK.pkg", "Packages/MacOSX10.4.Universal.pkg/Resources",
      "Packages/MacOSX10.4.Universal.pkg/Contents/Resources",
      "Packages/Packages/DevSDK.pkg/Contents",
      "Packages/Packages/Packages/MacOSX10.2.8.pkg",
      "Packages/MacOSX10.3.Patch.pkg/Contents",
      "Resources", "Applications", "Xcode.app/Contents/Resources",
      "Xcode.app/Contents/Developer/usr",
      "Xcode.app/Contents/Developer/Applications",
      "Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/usr",
      "Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/"
      "Library",
      "Xcode.app/Contents/Developer/Platforms/DeviceSupport",
      "Xcode.app/Contents/Developer/Toolchains/Other.xctoolchain",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/"
      "bin",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/"
      "lib/clang",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/"
      "lib/c++/v2",
      "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/"
      "include/clang",
      "NotXcode.app"};

  for (const char *path : yes)
    CHECK(sdk::mayContainSdk(path));

  for (const char *path : no) {
    ut::Context context(path);
    CHECK(!sdk::mayContainSdk(path));
  }

}
