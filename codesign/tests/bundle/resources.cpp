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

#include "bundle/resources.h"

#include "bundle/bundle.h"
#include "harness/bundles.h"
#include "test-framework/test.h"

namespace {

// Checks an app against a CodeResources file with one rule in "rules2" and
// no files. Returns the error; empty if the file was accepted.
std::string checkWithRule(const bundle::Bundle &bundle,
                          const std::string &pattern) {
  const std::string data =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<plist version=\"1.0\"><dict><key>files2</key><dict/>"
      "<key>rules2</key><dict><key>" + pattern + "</key><true/></dict>"
      "</dict></plist>";
  std::vector<std::string> problems;
  const bundle::NestedCodeInfo nested = [](const std::string &, util::Bytes &,
                                           std::string &, std::string &) {
    return false;
  };
  std::string error;
  bundle::checkCodeResources(bundle, util::Bytes(data.begin(), data.end()),
                             nested, problems, error);
  return error;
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
  // These needed hundreds of megabytes with glibc's regcomp.
  CHECK_EQ(checkWithRule(bundle, repeat("(", 18) + "p" + repeat(")+", 18)),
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

TEST("weak resource rules") {
  // SecStaticCode::hasWeakResourceRules() and
  // BundleDiskRep::allowedResourceOmissions() of Apple's
  // libsecurity_codesigning.
  const auto weak = [](const std::string &rules2,
                       const std::string &resources, bool &version1) {
    const std::string data =
        "<plist version=\"1.0\"><dict><key>files</key><dict/>"
        "<key>rules</key><dict/>" +
        (rules2.empty() ? std::string()
                        : "<key>files2</key><dict/><key>rules2</key><dict>" +
                              rules2 + "</dict>") +
        "</dict></plist>";
    return bundle::hasWeakRules(util::toBytes(data), resources, version1);
  };
  const std::string all = "<key>^.*</key><true/>";
  const std::string omit = "<dict><key>omit</key><true/></dict>";
  bool version1 = true;

  CHECK(!weak(all, "Resources/", version1));
  CHECK(!version1);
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
  CHECK(!weak("", "Resources/", version1));
  CHECK(version1);
}
