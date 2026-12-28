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


// The defaults of product types and platforms (src/build/defaults.h). The
// expected values are those that Apple's xcodebuild 26.6 shows for tools,
// libraries, frameworks, applications and bundles, on macosx and with
// -sdk iphoneos; the names in the tests differ.

#include <string>

#include "build/defaults.h"
#include "test-framework/test.h"

namespace {

settings::Table makeTable(const std::string &productType,
                          const std::string &platform,
                          const std::string *projectInstallPath = nullptr) {
  settings::Table table;
  table.push("TARGET_NAME", "Thing");
  table.push("PRODUCT_NAME", "$(TARGET_NAME)");
  build::pushDefaults(table);
  table.push("TARGET_BUILD_DIR", "/b");
  build::pushPlatformDefaults(*sdk::findPlatform(platform), "26.5", table);
  build::pushProductTypeDefaults(productType, *sdk::findPlatform(platform),
                                 projectInstallPath, table);
  return table;
}

} // unnamed namespace

TEST("a command line tool") {
  const settings::Table table =
      makeTable("com.apple.product-type.tool", "macosx");
  CHECK_EQ(table.get("EXECUTABLE_NAME"), "Thing");
  CHECK_EQ(table.get("FULL_PRODUCT_NAME"), "Thing");
  CHECK_EQ(table.get("INSTALL_PATH"), "/usr/local/bin");
  CHECK_EQ(table.get("PACKAGE_TYPE"),
           "com.apple.package-type.mach-o-executable");
  CHECK_EQ(table.get("STRIP_STYLE"), "all");
  CHECK_EQ(table.get("GCC_SYMBOLS_PRIVATE_EXTERN"), "YES");
  CHECK_EQ(table.get("CODESIGNING_FOLDER_PATH"), "/b/Thing");
  CHECK_EQ(table.get("SKIP_INSTALL"), "NO");
}

// As Xcode 27.3 shows it with -showBuildSettings.
TEST("the default of SUPPORTS_MACCATALYST is that of the type and of iOS") {
  for (const char *type : {"tool", "library.static", "library.dynamic",
                           "framework", "framework.static", "bundle",
                           "xpc-service", "bundle.unit-test"}) {
    ut::Context context(type);
    const std::string identifier =
        std::string("com.apple.product-type.") + type;
    CHECK_EQ(makeTable(identifier, "iphoneos").get("SUPPORTS_MACCATALYST"),
             "YES");
    CHECK(!makeTable(identifier, "macosx").isDefined("SUPPORTS_MACCATALYST"));
  }

  for (const char *type :
       {"application", "app-extension", "extensionkit-extension"}) {
    ut::Context context(type);
    CHECK_EQ(makeTable(std::string("com.apple.product-type.") + type,
                       "iphoneos")
                 .get("SUPPORTS_MACCATALYST"),
             "NO");
  }
}

TEST("libraries") {
  settings::Table table =
      makeTable("com.apple.product-type.library.static", "macosx");
  CHECK_EQ(table.get("FULL_PRODUCT_NAME"), "libThing.a");
  CHECK_EQ(table.get("MACH_O_TYPE"), "staticlib");
  CHECK_EQ(table.get("CODE_SIGNING_ALLOWED"), "NO");
  CHECK(!table.isDefined("GCC_INLINES_ARE_PRIVATE_EXTERN"));
  CHECK(!table.isDefined("GCC_SYMBOLS_PRIVATE_EXTERN"));

  // Xcode's templates set EXECUTABLE_PREFIX = lib in the project; it is no
  // default as for static libraries.
  table = makeTable("com.apple.product-type.library.dynamic", "macosx");
  CHECK_EQ(table.get("FULL_PRODUCT_NAME"), "Thing.dylib");
  CHECK_EQ(table.get("LD_DYLIB_INSTALL_NAME"),
           "/usr/local/lib/Thing.dylib");
  CHECK_EQ(table.get("MACH_O_TYPE"), "mh_dylib");
}

TEST("frameworks on macOS and iOS") {
  settings::Table table =
      makeTable("com.apple.product-type.framework", "macosx");
  CHECK_EQ(table.get("PRODUCT_BUNDLE_PACKAGE_TYPE"), "FMWK");
  CHECK_EQ(table.get("FULL_PRODUCT_NAME"), "Thing.framework");
  CHECK_EQ(table.get("EXECUTABLE_PATH"), "Thing.framework/Versions/A/Thing");
  CHECK_EQ(table.get("INFOPLIST_PATH"),
           "Thing.framework/Versions/A/Resources/Info.plist");
  CHECK_EQ(table.get("PUBLIC_HEADERS_FOLDER_PATH"),
           "Thing.framework/Versions/A/Headers");
  CHECK_EQ(table.get("LD_DYLIB_INSTALL_NAME"),
           "/Library/Frameworks/Thing.framework/Versions/A/Thing");
  CHECK_EQ(table.get("CODESIGNING_FOLDER_PATH"),
           "/b/Thing.framework/Versions/A");
  CHECK_EQ(table.get("PKGINFO_PATH"), "Thing.framework/PkgInfo");
  CHECK_EQ(table.get("SHARED_SUPPORT_FOLDER_PATH"),
           "Thing.framework/Versions/A/Resources");
  CHECK_EQ(table.get("VERSIONS_FOLDER_PATH"), "Thing.framework/Versions");

  table = makeTable("com.apple.product-type.framework", "iphoneos");
  CHECK_EQ(table.get("EXECUTABLE_PATH"), "Thing.framework/Thing");
  CHECK_EQ(table.get("INFOPLIST_PATH"), "Thing.framework/Info.plist");
  CHECK_EQ(table.get("PUBLIC_HEADERS_FOLDER_PATH"),
           "Thing.framework/Headers");
  CHECK_EQ(table.get("SHARED_SUPPORT_FOLDER_PATH"), "Thing.framework");
}

TEST("applications and bundles") {
  settings::Table table =
      makeTable("com.apple.product-type.application", "macosx");
  CHECK_EQ(table.get("FULL_PRODUCT_NAME"), "Thing.app");
  CHECK_EQ(table.get("EXECUTABLE_PATH"), "Thing.app/Contents/MacOS/Thing");
  CHECK_EQ(table.get("INFOPLIST_PATH"), "Thing.app/Contents/Info.plist");
  CHECK_EQ(table.get("UNLOCALIZED_RESOURCES_FOLDER_PATH"),
           "Thing.app/Contents/Resources");
  CHECK_EQ(table.get("PUBLIC_HEADERS_FOLDER_PATH"),
           "Thing.app/Contents/Headers");
  CHECK_EQ(table.get("INSTALL_PATH"), "/Applications");
  CHECK_EQ(table.get("CODESIGNING_FOLDER_PATH"), "/b/Thing.app");

  table = makeTable("com.apple.product-type.application", "iphoneos");
  CHECK_EQ(table.get("EXECUTABLE_PATH"), "Thing.app/Thing");
  CHECK_EQ(table.get("INFOPLIST_PATH"), "Thing.app/Info.plist");

  table = makeTable("com.apple.product-type.bundle", "macosx");
  CHECK_EQ(table.get("FULL_PRODUCT_NAME"), "Thing.bundle");
  CHECK_EQ(table.get("MACH_O_TYPE"), "mh_bundle");
  CHECK_EQ(table.get("STRIP_STYLE"), "non-global");
  CHECK_EQ(table.get("INFOPLIST_PATH"), "Thing.bundle/Contents/Info.plist");
  CHECK(!table.isDefined("GCC_SYMBOLS_PRIVATE_EXTERN"));
  // Measured with genplist (no INSTALL_PATH) and bundle (INSTALL_PATH set).
  CHECK_EQ(table.get("SKIP_INSTALL"), "YES");
  const std::string installPath = "/Library/Bundles";
  table = makeTable("com.apple.product-type.bundle", "macosx", &installPath);
  CHECK_EQ(table.get("SKIP_INSTALL"), "NO");
}

TEST("an App Clip is an app with settings of its own") {
  const char *const type =
      "com.apple.product-type.application.on-demand-install-capable";
  const settings::Table table = makeTable(type, "iphoneos");
  CHECK_EQ(table.get("FULL_PRODUCT_NAME"), "Thing.app");
  CHECK_EQ(table.get("MACH_O_TYPE"), "mh_execute");
  CHECK_EQ(table.get("SKIP_INSTALL"), "YES");
  CHECK_EQ(table.get("PRODUCT_SPECIFIC_LDFLAGS"), "-framework AppClip");
  CHECK_EQ(table.get("ASSETCATALOG_COMPILER_STANDALONE_ICON_BEHAVIOR"),
           "none");
  CHECK_EQ(table.get("SUPPORTS_ON_DEMAND_RESOURCES"), "NO");
  CHECK_EQ(table.get("SUPPORTS_MACCATALYST"), "NO");
  CHECK(build::isApplication(type));
  CHECK_EQ(std::string(build::getDefaultEntitlement(type)),
           "com.apple.developer.on-demand-install-capable");
}

TEST("only bundles of device platforms are shallow") {
  const char *app = "com.apple.product-type.application";
  const char *tool = "com.apple.product-type.tool";
  CHECK_EQ(makeTable(app, "macosx").get("SHALLOW_BUNDLE"), "NO");
  CHECK_EQ(makeTable(app, "iphoneos").get("SHALLOW_BUNDLE"), "YES");
  CHECK_EQ(makeTable(tool, "iphoneos").get("SHALLOW_BUNDLE"), "NO");
}

TEST("a target with an empty INSTALL_PATH is not installed") {
  // Measured with a tool and a static library with INSTALL_PATH = "" in
  // the target (m3-misc).
  const std::string empty;
  CHECK_EQ(makeTable("com.apple.product-type.tool", "macosx", &empty)
               .get("SKIP_INSTALL"),
           "YES");
  CHECK_EQ(makeTable("com.apple.product-type.library.static", "macosx",
                     &empty)
               .get("SKIP_INSTALL"),
           "YES");
}

TEST("an aggregate target has no product settings") {
  // Measured with the target everything of schemes-user.
  const settings::Table table = makeTable("", "macosx");
  CHECK(!table.isDefined("MACH_O_TYPE"));
  CHECK(!table.isDefined("INSTALL_PATH"));
  CHECK(!table.isDefined("EXECUTABLE_NAME"));
  CHECK(!table.isDefined("FULL_PRODUCT_NAME"));
  CHECK(!table.isDefined("PRODUCT_MODULE_NAME"));
  CHECK(!table.isDefined("LIBRARY_FLAG_PREFIX"));
  CHECK_EQ(table.get("CODE_SIGNING_ALLOWED"), "NO");
  CHECK_EQ(table.get("SKIP_INSTALL"), "YES");
}

TEST("the platforms macosx and iphoneos") {
  settings::Table table = makeTable("com.apple.product-type.tool", "macosx");
  CHECK_EQ(table.get("ARCHS_STANDARD_32_64_BIT"), "arm64 x86_64 i386");
  CHECK_EQ(table.get("DEPLOYMENT_TARGET_SETTING_NAME"),
           "MACOSX_DEPLOYMENT_TARGET");
  CHECK_EQ(table.get("CODE_SIGN_IDENTITY"), "-");
  CHECK_EQ(table.get("PLATFORM_PREFERRED_ARCH"), "x86_64");
  CHECK(!table.isDefined("EFFECTIVE_PLATFORM_NAME"));

  table = makeTable("com.apple.product-type.tool", "iphoneos");
  CHECK_EQ(table.get("ARCHS_STANDARD_32_64_BIT"), "armv7 arm64");
  CHECK_EQ(table.get("ARCHS_STANDARD_32_BIT"), "armv7");
  CHECK_EQ(table.get("DEAD_CODE_STRIPPING"), "YES");
  CHECK_EQ(table.get("INFOPLIST_OUTPUT_FORMAT"), "binary");
  CHECK_EQ(table.get("PLATFORM_DISPLAY_NAME"), "iOS");
  CHECK_EQ(table.get("SWIFT_PLATFORM_TARGET_PREFIX"), "ios");
  CHECK_EQ(table.get("TARGETED_DEVICE_FAMILY"), "1");

  table = makeTable("com.apple.product-type.tool", "appletvos");
  CHECK(!table.isDefined("TARGETED_DEVICE_FAMILY"));
}

TEST("devices sign with an identity, simulators ad hoc") {
  // The DefaultProperties of the SDKSettings.json of the iOS 27.3 SDKs.
  settings::Table table = makeTable("com.apple.product-type.tool", "iphoneos");
  CHECK_EQ(table.get("CODE_SIGN_IDENTITY"), "Apple Development");
  CHECK_EQ(table.get("AD_HOC_CODE_SIGNING_ALLOWED"), "NO");

  for (const char *platform :
       {"iphonesimulator", "appletvsimulator", "watchsimulator",
        "xrsimulator"}) {
    ut::Context context(platform);
    table = makeTable("com.apple.product-type.tool", platform);
    CHECK_EQ(table.get("CODE_SIGN_IDENTITY"), "-");
    CHECK_EQ(table.get("AD_HOC_CODE_SIGNING_ALLOWED"), "YES");
    // Measured with -showBuildSettings of the tool project.
    CHECK_EQ(table.get("OBJC_ABI_VERSION"), "2");
    CHECK_EQ(table.get("GCC_OBJC_LEGACY_DISPATCH"), "YES");
  }

  table = makeTable("com.apple.product-type.tool", "macosx");
  CHECK(!table.isDefined("OBJC_ABI_VERSION"));
  CHECK(!table.isDefined("GCC_OBJC_LEGACY_DISPATCH"));
}

TEST("the settings of an SDK") {
  sdk::SDK found;
  found.path = "/sdks/MacOSX26.5.sdk";
  found.canonicalName = "macosx26.5";
  found.version = "26.5";
  found.platform = sdk::findPlatform("macosx");

  settings::Table table;
  table.push("SDKROOT", "macosx");
  build::pushSDKSettings(found, table);
  CHECK_EQ(table.get("SDKROOT"), "/sdks/MacOSX26.5.sdk");
  CHECK_EQ(table.get("SDK_DIR_macosx"), "/sdks/MacOSX26.5.sdk");
  CHECK_EQ(table.get("SDK_DIR_macosx26_5"), "/sdks/MacOSX26.5.sdk");
  CHECK_EQ(table.get("SDK_NAMES"), "macosx26.5");
  CHECK_EQ(table.get("SDK_VERSION_ACTUAL"), "260500");
  CHECK_EQ(table.get("SDK_VERSION_MINOR"), "260500");
}

TEST("the warning for 64 to 32 bit conversions depends on the architecture") {
  // Apple's log has -Wshorten-64-to-32 for x86_64 and arm64 and
  // -Wno-shorten-64-to-32 for arm64e (ios-arch); -showBuildSettings
  // prints NO.
  settings::Table table = makeTable("com.apple.product-type.tool", "macosx");
  CHECK_EQ(table.get("GCC_WARN_64_TO_32_BIT_CONVERSION"), "NO");

  for (const char *arch : {"x86_64", "arm64", "arm64e"}) {
    ut::Context context(arch);
    settings::ConditionValues values;
    values.set("arch", arch);
    table.setConditionValues(values);
    CHECK_EQ(table.get("GCC_WARN_64_TO_32_BIT_CONVERSION"),
             std::string(arch) == "arm64e" ? "NO" : "YES");
  }
}
