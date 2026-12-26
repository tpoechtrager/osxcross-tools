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

// The rules of a CodeResources file.

#include "common/codesign/bundle/resources.h"

#include "common/codesign/bundle/bundle.h"
#include "harness/bundles.h"
#include "test-framework/test.h"

namespace {

// Checks an app against a CodeResources file with these rules in "rules2"
// and no files. Returns the detail if the rules are invalid, else "".
std::string checkRules(const bundle::Bundle &bundle,
                       const std::string &rules) {
  const std::string data =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<plist version=\"1.0\"><dict><key>files</key><dict/>"
      "<key>rules</key><dict/><key>files2</key><dict/>"
      "<key>rules2</key><dict>" + rules + "</dict></dict></plist>";
  bundle::ResourceResult result;
  std::string error;
  bundle::checkCodeResources(bundle, util::Bytes(data.begin(), data.end()),
                             bundle::ResourceOptions(), nullptr, result,
                             error);

  if (!error.empty())
    return error;

  CHECK_EQ(result.status, result.detail.empty()
                              ? verify::VALID
                              : verify::INVALID_RESOURCE_RULES);
  return result.detail;
}

std::string checkWithRules(const bundle::Bundle &bundle,
                           const std::vector<std::string> &patterns) {
  std::string rules;

  for (const std::string &pattern : patterns)
    rules += "<key>" + pattern + "</key><true/>";

  return checkRules(bundle, rules);
}

std::string checkWithRule(const bundle::Bundle &bundle,
                          const std::string &pattern) {
  return checkWithRules(bundle, {pattern});
}

std::string repeat(const std::string &text, size_t count) {
  std::string result;

  for (size_t i = 0; i < count; ++i)
    result += text;

  return result;
}

} // unnamed namespace

TEST("a CodeResources rule with a repetition of a repetition is invalid") {
  bundle::Bundle bundle;
  std::string error;
  REQUIRE(bundle::openBundle(harness::makeMacApp(), "", bundle, error));
  // Apple's regcomp rejects these with REG_BADRPT. glibc's accepts them and
  // needs 40 to 700 MB for each.
  const char *const message = "invalid resource rule ";
  const std::string stacked = "^Resources/p" + repeat("+", 20);
  CHECK_EQ(checkWithRule(bundle, stacked), message + stacked);
  const std::string intervals = "^p" + repeat("{9}", 5);
  CHECK_EQ(checkWithRule(bundle, intervals), message + intervals);
}

TEST("CodeResources rules with deeply nested groups") {
  bundle::Bundle bundle;
  std::string error;
  REQUIRE(bundle::openBundle(harness::makeMacApp(), "", bundle, error));
  // glibc's regcomp needs much memory for these.
  CHECK_EQ(checkWithRule(bundle, repeat("(", 14) + "p" + repeat(")+", 14)),
           "");
  CHECK_EQ(checkWithRule(bundle, repeat("(", 100) + "p" + repeat(")*", 100)),
           "");
}

TEST("CodeResources rules with repetitions that real rules use") {
  bundle::Bundle bundle;
  std::string error;
  REQUIRE(bundle::openBundle(harness::makeMacApp(), "", bundle, error));
  CHECK_EQ(checkWithRule(bundle, "^Resources/.*"), "");
  CHECK_EQ(checkWithRule(bundle, "^(Frameworks|PlugIns)/.+\\.(png|jpg)$"), "");
  CHECK_EQ(checkWithRule(bundle, "^[0-9a-f]{40}$"), "");
  CHECK_EQ(checkWithRule(bundle, "^[]+{(]{2,8}x+$"), "");
  CHECK_EQ(checkWithRule(bundle, "^(a+)(b+)(c+)(d+)(e+)(f+)(g+)(h+)(i+)$"),
           "");
  CHECK_EQ(checkWithRule(bundle, "^a" + repeat("\\+", 40) + "$"), "");
}

TEST("CodeResources rules that need too much time or memory") {
  bundle::Bundle bundle;
  std::string error;
  REQUIRE(bundle::openBundle(harness::makeMacApp(), "", bundle, error));
  const std::string message = "invalid resource rule ";
  const std::string group = repeat("(", 6) + "()" + repeat("{255})", 6);
  CHECK_EQ(checkWithRule(bundle, group), message + group);

  // Each of them is accepted, but the limit is for all of them.
  std::vector<std::string> patterns;

  for (int i = 0; i < 100; ++i)
    patterns.push_back("^p" + std::to_string(i) + "(a{100}){100}$");

  CHECK_EQ(checkWithRule(bundle, patterns[0]), "");
  CHECK_CONTAINS(checkWithRules(bundle, patterns), message);
  patterns.resize(5);
  CHECK_EQ(checkWithRules(bundle, patterns), "");
}

TEST("the values of CodeResources rules") {
  bundle::Bundle bundle;
  std::string error;
  REQUIRE(bundle::openBundle(harness::makeMacApp(), "", bundle, error));
  const auto accepts = [&](const std::string &value) {
    return checkRules(bundle, "<key>^x$</key>" + value).empty();
  };
  const auto dict = [](const std::string &content) {
    return "<dict><key>" + content + "</dict>";
  };
  // As Apple's codesign on macOS 26.
  CHECK(accepts("<true/>"));
  CHECK(accepts("<false/>"));
  CHECK(accepts("<dict/>"));
  CHECK(accepts(dict("weight</key><real>-1</real>")));
  CHECK(accepts(dict("weight</key><integer>4294967295</integer>")));
  CHECK(accepts(dict("omit</key><false/>")));
  CHECK(accepts(dict("unknown</key><string>x</string>")));

  CHECK(!accepts("<integer>1</integer>"));
  CHECK(!accepts("<real>1</real>"));
  CHECK(!accepts("<string>x</string>"));
  CHECK(!accepts("<array/>"));
  CHECK(!accepts(dict("weight</key><string>20</string>")));
  CHECK(!accepts(dict("weight</key><integer>4294967296</integer>")));
  CHECK(!accepts(dict("weight</key><real>nan</real>")));
  CHECK(!accepts(dict("weight</key><real>1.5</real>")));
  CHECK(!accepts(dict("omit</key><integer>1</integer>")));
  CHECK(!accepts(dict("optional</key><integer>1</integer>")));
  CHECK(!accepts(dict("nested</key><string>true</string>")));
}

TEST("the rule false omits a file") {
  const std::string app = harness::makeMacApp();
  bundle::Bundle bundle;
  std::string error;
  REQUIRE(bundle::openBundle(app, "", bundle, error));
  const auto check = [&](const std::string &rule) {
    const std::string data =
        "<plist version=\"1.0\"><dict><key>files</key><dict/>"
        "<key>rules</key><dict/><key>files2</key><dict/>"
        "<key>rules2</key><dict><key>^Resources/a.txt$</key>" + rule +
        "<key>^Resources/a</key><dict><key>weight</key><real>0</real></dict>"
        "</dict></dict></plist>";
    bundle::ResourceResult result;
    CHECK(bundle::checkCodeResources(
        bundle, util::toBytes(data), bundle::ResourceOptions(), nullptr,
        result, error));
    return result.problems;
  };
  CHECK_EQ(check("<true/>"),
           std::vector<std::string>({"file added: Resources/a.txt"}));
  CHECK_EQ(check("<false/>"), std::vector<std::string>());
}

TEST("weak resource rules") {
  // SecStaticCode::hasWeakResourceRules() and
  // BundleDiskRep::allowedResourceOmissions() of Apple's
  // libsecurity_codesigning.
  const auto weak = [](const std::string &rules, const std::string &resources,
                       bool version1) {
    plist::Value value;
    REQUIRE(plist::parse("<plist version=\"1.0\"><dict>" + rules +
                             "</dict></plist>",
                         value));
    return bundle::hasWeakRules(value, version1, resources);
  };
  const std::string all = "<key>^.*</key><true/>";
  const std::string omit = "<dict><key>omit</key><true/></dict>";
  const bool version1 = false;

  CHECK(!weak(all, "Resources/", version1));
  CHECK(!weak(all + "<key>^Info\\.plist$</key>" + omit +
                  "<key>^PkgInfo$</key>" + omit +
                  "<key>^(.*/)?\\.DS_Store$</key>" + omit +
                  "<key>^Resources/.*\\.lproj/locversion.plist$</key>" +
                  omit,
              "Resources/", version1));
  CHECK(weak(all + "<key>^.*\\.lproj/locversion.plist$</key>" + omit,
             "Resources/", version1));
  CHECK(!weak(all + "<key>^.*\\.lproj/locversion.plist$</key>" + omit, "",
              version1));
  // The rules of the shallow signature of IOKit.framework in the iOS
  // simulator runtime of Xcode 12.5.1, now a versioned framework.
  CHECK(weak(all + "<key>^.*\\.lproj/locversion.plist$</key>" + omit, "./",
             version1));
  CHECK(weak("<key>^x</key><false/>", "", version1));
  CHECK(weak("<key>^.*</key><dict><key>weight</key><real>1</real></dict>",
             "", version1));
  CHECK(weak("", "Resources/", version1));
  CHECK(weak(all, "Resources/", /*version1=*/true));
  CHECK(!weak("<key>^Resources/</key><true/>", "Resources/",
              /*version1=*/true));
  CHECK(weak("<key>^Resources/</key><true/><key>^Resources/x</key>" + omit,
             "Resources/", /*version1=*/true));
}
