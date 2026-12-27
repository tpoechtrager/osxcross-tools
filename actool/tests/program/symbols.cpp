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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include <string>
#include <vector>

#include "harness/catalog.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The files with generated asset symbols. The expected names and texts were
// measured with Apple's actool 27.3.

using harness::color;
using harness::compileFor;
using harness::count;
using harness::entry;
using harness::makeGroup;
using harness::path;
using harness::read;
using harness::write;

namespace {

void colorSet(const std::string &folder) {
  harness::makeSet("A.xcassets/" + folder + ".colorset", "colors",
                   {entry(color("1.0"))});
}

void namespaceGroup(const std::string &folder) {
  write("A.xcassets/" + folder + "/Contents.json",
        "{" + harness::Info + ",\"properties\":{\"provides-namespace\":true}}");
}

struct Symbols {
  harness::Result result;
  std::string swift, objc, index;
};

Symbols generate(const std::vector<std::string> &extra = {},
                 const std::string &platform = "macosx",
                 const std::string &target = "14.0") {
  std::vector<std::string> args = {"--bundle-identifier",
                                   "org.example.app",
                                   "--generate-swift-asset-symbols",
                                   path("out/s.swift"),
                                   "--generate-objc-asset-symbols",
                                   path("out/s.h"),
                                   "--generate-asset-symbol-index",
                                   path("out/index.plist")};
  args.insert(args.end(), extra.begin(), extra.end());

  Symbols symbols;
  symbols.result = compileFor(platform, target, args);
  CHECK_EQ(symbols.result.status, 0);
  symbols.swift = read("out/s.swift");
  symbols.objc = read("out/s.h");
  symbols.index = read("out/index.plist");
  return symbols;
}

bool contains(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}

} // unnamed namespace

TEST("the names of asset symbols are those of Apple's actool") {
  static const struct {
    const char *name, *swift, *objc;
  } Names[] = {
      {"2fast", "_2Fast", "2Fast"},
      {"Brand Color 2", "brandColor2", "BrandColor2"},
      {"AccentColor", "accent", "AccentColor"},
      {"XMLParser", "xmlParser", "XMLParser"},
      {"URLs", "urLs", "URLs"},
      {"HTTP2", "HTTP_2", "_HTTP_2"},
      {"HTTP2Server", "http2Server", "HTTP2Server"},
      {"iOSIcon", "iOSIcon", "IOSIcon"},
      {"IOSIcon2", "iosIcon2", "IOSIcon2"},
      {"ALL_CAPS", "ALL_CAPS", "_ALL_CAPS"},
      {"FOO_Image", "FOO", "FOOImage"},
      {"1A", "_1_A", "_1_A"},
      {"9 lives", "_9Lives", "9Lives"},
      {"BarColorImage", "bar", "BarColorImage"},
      {"icon.small@2x", "iconSmall2X", "IconSmall2X"},
      {"100%", "_100", "100"},
      {"class", "`class`", "Class"},
      {"Default", "`default`", "Default"},
      {"Any", "any", "Any"},
      {"caf\xc3\xa9", "caf\xc3\xa9", "Caf"},
      {"\xc3\x9c"
       "ber uns",
       "\xc3\xbc"
       "berUns",
       "berUns"},
      {"\xc3\x9f"
       "ig",
       "\xc3\x9f"
       "ig",
       "SSig"},
      {"\xc3\x84\xc3\x96_X", "\xc3\x84\xc3\x96_X", "_\xc3\x84\xc3\x96_X"}};
  makeGroup("A.xcassets");
  for (const auto &name : Names)
    colorSet(name.name);
  const Symbols symbols = generate();

  for (const auto &name : Names) {
    const std::string resource =
        std::string("    static let ") + name.swift +
        " = DeveloperToolsSupport.ColorResource(name: \"" + name.name +
        "\", bundle: resourceBundle)\n";
    const std::string constant =
        std::string("static NSString * const ACColorName") + name.objc +
        " AC_SWIFT_PRIVATE = @\"" + name.name + "\";\n";
    if (!contains(symbols.swift, resource))
      FAIL(resource);
    if (!contains(symbols.objc, constant))
      FAIL(constant);
  }
}

TEST("namespaces, names that collide and names without a symbol") {
  makeGroup("A.xcassets");
  namespaceGroup("Icons");
  makeGroup("A.xcassets/Icons/Plain");
  colorSet("Icons/Plain/Deep \"blue\"");
  colorSet("brand-color");
  colorSet("brandColor");
  colorSet("!!");
  namespaceGroup("twin");
  colorSet("twin/a");
  namespaceGroup("Twin Color");
  colorSet("Twin Color/b");
  const Symbols symbols = generate();

  CHECK(contains(symbols.swift,
                 "    enum Icons {\n\n        /// The \"Icons/Deep "
                 "\\\"blue\\\"\" asset catalog color resource.\n        static "
                 "let deepBlue = "));
  CHECK(contains(symbols.swift,
                 "#warning(\"The \\\"brandColor\\\" color asset name resolves "
                 "to the symbol \\\"brand\\\" which already exists. Try "
                 "renaming the asset.\")"));
  CHECK(contains(symbols.swift, "#warning(\"The \\\"!!\\\" color asset name "
                                "resolves to an empty symbol."));
  CHECK(
      contains(symbols.swift, "namespace resolves to the symbol \\\"Twin\\\""));
  CHECK(contains(symbols.objc, "ACColorNameIconsDeepBlue "));
  CHECK(contains(symbols.objc,
                 "#warning The \"brandColor\" color asset name resolves to "
                 "the symbol \"ACColorNameBrandColor\" which already exists."));
  CHECK(contains(symbols.index, "<string>deepBlue</string>"));
  CHECK(contains(symbols.index, "<string>./Icons/Plain/Deep "));
  // The assets and the namespaces are in the order of their names.
  CHECK(symbols.swift.find("enum Icons") <
        symbols.swift.find("static let brand"));
  CHECK(symbols.swift.find("enum Twin {") <
        symbols.swift.find("static let brand"));
}

TEST("asset symbols before macOS 14 and iOS 17 declare the resource types") {
  makeGroup("A.xcassets");
  colorSet("One");
  static const struct {
    const char *platform, *target;
    bool declares;
  } Targets[] = {{"macosx", "13.9", true},
                 {"macosx", "14.0", false},
                 {"iphoneos", "16.4", true},
                 {"iphonesimulator", "17.0", false}};
  for (const auto &target : Targets) {
    const Symbols symbols =
        generate({"--target-device", "iphone", "--target-device", "mac"},
                 target.platform, target.target);
    CHECK_EQ(contains(symbols.swift, "struct ColorResource:"), target.declares);
    CHECK_EQ(contains(symbols.swift, "extension ColorResource {"),
             target.declares);
    CHECK_EQ(contains(symbols.swift,
                      "extension DeveloperToolsSupport.ColorResource {"),
             !target.declares);
    // Only the declarations for older systems end without a newline.
    CHECK_EQ(symbols.swift.back(), target.declares ? 'f' : '\n');
  }
}

TEST("the frameworks and extensions of asset symbols") {
  makeGroup("A.xcassets");
  colorSet("One");
  Symbols symbols = generate();
  CHECK_EQ(count(symbols.swift, "static var one: "), 4u);
  CHECK(contains(symbols.swift, "extension AppKit.NSColor"));

  symbols = generate({"--generate-asset-symbol-framework-support", "SwiftUI"});
  CHECK_EQ(count(symbols.swift, "static var one: "), 2u);
  CHECK(!contains(symbols.swift, "AppKit"));
  CHECK(!contains(symbols.swift, "UIKit"));

  symbols = generate({"--generate-swift-asset-symbol-extensions", "NO"});
  CHECK(!contains(symbols.swift, "static var"));
  CHECK(!contains(symbols.swift, "import SwiftUI"));
  CHECK(contains(symbols.swift, "static let one = "));
}

TEST("asset symbols are written instead of Assets.car") {
  makeGroup("A.xcassets");
  harness::makeSet("A.xcassets/Empty.colorset", "colors",
                   {"{\"idiom\":\"universal\"}"});
  harness::makeSet("A.xcassets/Phone.colorset", "colors",
                   {"{\"idiom\":\"iphone\"," + color("1.0") + "}"});
  makeGroup("A.xcassets/Star.symbolset");
  const Symbols symbols = generate({"--skip-unsupported"});
  CHECK(!ut::pathExists(path("out/Assets.car")));
  // Only what is in the app has a symbol, and symbol sets, which the code
  // could not be compiled without.
  CHECK(!contains(symbols.swift, "static let empty"));
  CHECK(!contains(symbols.swift, "static let phone"));
  CHECK(contains(symbols.swift, "ImageResource(name: \"Star\""));
  // The bundle identifier comes with the colors.
  CHECK(!contains(symbols.objc, "ACBundleID"));
  CHECK(contains(symbols.objc, "ACImageNameStar "));
}

TEST("asset symbols without a bundle identifier are not generated") {
  makeGroup("A.xcassets");
  colorSet("One");
  const harness::Result result =
      compileFor("macosx", "14.0",
                 {"--generate-swift-asset-symbols", path("out/s.swift")});
  CHECK_EQ(result.status, 0);
  CHECK(!ut::pathExists(path("out/s.swift")));
  CHECK(ut::pathExists(path("out/Assets.car")));
  CHECK(contains(result.out, "only with --bundle-identifier"));
}
