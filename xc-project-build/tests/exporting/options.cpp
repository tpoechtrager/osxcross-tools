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

#include "exporting/options.h"

#include "test-framework/test.h"

namespace {

struct Parsed {
  bool ok;
  exporting::ExportOptions options;
  std::vector<std::string> warnings;
  std::string error;
};

Parsed parse(const std::string &members, bool macOS = false) {
  plist::Value value;
  REQUIRE(plist::parse("<plist version=\"1.0\"><dict>" + members +
                           "</dict></plist>",
                       value));
  Parsed result;
  result.ok = exporting::parseExportOptions(value, macOS, result.options,
                                            result.warnings, result.error);
  return result;
}

std::string key(const std::string &name, const std::string &value) {
  return "<key>" + name + "</key><string>" + value + "</string>";
}

} // unnamed namespace

TEST("methods and their older names") {
  CHECK_EQ(parse("").options.methodName, "debugging");
  Parsed result = parse(key("method", "ad-hoc"));
  CHECK(result.ok);
  CHECK(result.options.method == exporting::RELEASE_TESTING);
  CHECK_EQ(result.warnings.size(), 1u);
  CHECK(parse(key("method", "app-store"), true).options.method ==
        exporting::APP_STORE_CONNECT);
  CHECK(parse(key("method", "developer-id"), true).ok);
  CHECK_EQ(parse(key("method", "developer-id")).error,
           "exportOptionsPlist error for key \"method\" expected one "
           "{app-store-connect, release-testing, enterprise, debugging, "
           "validation} but found developer-id");
  CHECK_EQ(parse(key("method", "x"), true).error,
           "exportOptionsPlist error for key \"method\" expected one "
           "{app-store-connect, debugging, developer-id, mac-application, "
           "validation} but found x");
  CHECK_EQ(parse("<key>method</key><true/>").error,
           "Failed to decode \"method\". Expected to decode String but found "
           "a boolean instead.");
}

TEST("options that need Apple's servers or are not made") {
  CHECK(parse(key("destination", "export")).ok);
  CHECK_CONTAINS(parse(key("destination", "upload")).error,
                 "Nothing is sent to or loaded from Apple");
  CHECK(!parse(key("signingStyle", "automatic")).ok);
  CHECK(!parse(key("thinning", "&lt;thin-for-all-variants&gt;")).ok);
  CHECK(parse(key("thinning", "&lt;none&gt;")).ok);
  CHECK(!parse(key("distributionBundleIdentifier", "a")).ok);
  CHECK(!parse("<key>testFlightInternalTestingOnly</key><true/>").ok);
  CHECK(parse("<key>testFlightInternalTestingOnly</key><false/>").ok);
  CHECK_EQ(parse(key("unknownKey", "a")).warnings.size(), 1u);
}

TEST("profiles, manifest and iCloud environment") {
  const Parsed result = parse("<key>provisioningProfiles</key><dict>" +
                              key("org.a", "Name") + "</dict>");
  CHECK(result.ok);
  CHECK_EQ(result.options.profiles.at("org.a"), "Name");
  const std::string manifest =
      "<key>manifest</key><dict>" + key("appURL", "a") +
      key("displayImageURL", "b") + key("fullSizeImageURL", "c") + "</dict>";
  CHECK(parse(manifest + key("method", "release-testing")).ok);
  CHECK(!parse(manifest + key("method", "app-store-connect")).ok);
  CHECK(!parse(manifest, true).ok);
  CHECK(!parse("<key>manifest</key><dict>" + key("appURL", "a") + "</dict>")
             .ok);
  CHECK(!parse(key("iCloudContainerEnvironment", "Test")).ok);
  const std::string installer = key("installerSigningCertificate", "Name");
  CHECK(parse(installer + key("method", "app-store-connect"), true).ok);
  CHECK(!parse(installer + key("method", "developer-id"), true).ok);
  CHECK(!parse(installer + key("method", "app-store-connect")).ok);
}
