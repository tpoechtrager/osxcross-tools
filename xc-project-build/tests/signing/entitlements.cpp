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

#include "signing/entitlements.h"

#include "test-framework/test.h"

namespace {

plist::Value boolean(bool value) { return plist::makeBoolean(value); }

profile::Profile makeProfile(bool development, bool macOS = false) {
  profile::Profile profile;
  profile.name = "P";
  profile.platforms = {macOS ? "OSX" : "iOS"};
  profile.prefixes = {"PREFIX9999"};
  profile.teams = {"TEAM123456"};
  profile.entitlements = plist::makeDict();
  profile.entitlements.set(macOS ? "com.apple.application-identifier"
                                 : "application-identifier",
                           plist::makeString("PREFIX9999.org.a.*"));
  profile.entitlements.set("com.apple.developer.team-identifier",
                           plist::makeString("TEAM123456"));

  if (!macOS)
    profile.entitlements.set("get-task-allow", boolean(development));

  return profile;
}

struct Result {
  bool ok;
  plist::Value value;
  std::string error;
};

// 'source' is also the entitlements without a profile, with what the
// planner adds for debugging.
Result apply(const profile::Profile &profile, plist::Value source,
             signing::ProfileEntitlements options =
                 signing::ProfileEntitlements()) {
  options.bundleID = "org.a.app";
  options.team = "TEAM123456";
  Result result;
  result.value = source;

  if (result.value["com.apple.security.get-task-allow"].type ==
      plist::Value::NONE)
    result.value.set("com.apple.security.get-task-allow", boolean(true));

  result.ok = signing::addProfileEntitlements(profile, options, source,
                                              result.value, result.error);
  return result;
}

} // unnamed namespace

TEST("get-task-allow comes from the profile") {
  const Result development = apply(makeProfile(true), plist::makeDict());
  CHECK(development.ok);
  CHECK_EQ(development.value["application-identifier"].string,
           "PREFIX9999.org.a.app");
  CHECK(development.value["get-task-allow"].boolean);
  CHECK(development.value["com.apple.security.get-task-allow"].type ==
        plist::Value::NONE);

  const Result distribution = apply(makeProfile(false), plist::makeDict());
  CHECK(distribution.ok);
  CHECK(!distribution.value["get-task-allow"].boolean);

  // A project that does not want it keeps it off.
  plist::Value off = plist::makeDict();
  off.set("get-task-allow", boolean(false));
  CHECK(!apply(makeProfile(true), off).value["get-task-allow"].boolean);

  // One that wants it cannot have more than the profile.
  plist::Value on = plist::makeDict();
  on.set("get-task-allow", boolean(true));
  CHECK(!apply(makeProfile(false), on).ok);
}

TEST("a product to install loses get-task-allow") {
  signing::ProfileEntitlements options;
  options.postprocessing = true;
  CHECK(apply(makeProfile(true), plist::makeDict(), options)
            .value["get-task-allow"]
            .type == plist::Value::NONE);
  options.keepGetTaskAllow = true;
  CHECK(apply(makeProfile(true), plist::makeDict(), options)
            .value["get-task-allow"]
            .boolean);
}

TEST("an application identifier of another product") {
  plist::Value source = plist::makeDict();
  source.set("application-identifier",
             plist::makeString("PREFIX9999.org.a.other"));
  const Result result = apply(makeProfile(true), source);
  CHECK(!result.ok);
  CHECK_CONTAINS(result.error, "is not 'PREFIX9999.org.a.app'");
}

TEST("macOS keeps the entitlements of the hardened runtime") {
  signing::ProfileEntitlements options;
  options.macOS = true;
  const Result result =
      apply(makeProfile(true, /*macOS=*/true), plist::makeDict(), options);
  CHECK(result.ok);
  CHECK_EQ(result.value["com.apple.application-identifier"].string,
           "PREFIX9999.org.a.app");
  CHECK(result.value["com.apple.security.get-task-allow"].boolean);
  CHECK(result.value["get-task-allow"].type == plist::Value::NONE);
}

namespace {

plist::Value strings(const std::vector<std::string> &texts) {
  plist::Value array = plist::makeArray();

  for (const std::string &text : texts)
    array.append(plist::makeString(text));

  return array;
}

Result exportWith(const profile::Profile *profile, const plist::Value &source,
                  bool debugging, bool macOS = false) {
  signing::ExportEntitlements options;
  options.bundleID = "org.a.app";
  options.team = "TEAM123456";
  options.debugging = debugging;
  options.macOS = macOS;
  Result result;
  result.ok = signing::getExportEntitlements(profile, options, source,
                                             result.value, result.error);
  return result;
}

} // unnamed namespace

TEST("an export replaces what depends on the profile") {
  profile::Profile profile = makeProfile(false);
  profile.entitlements.set("aps-environment",
                           plist::makeString("production"));
  profile.entitlements.set(
      "com.apple.developer.icloud-container-environment",
      strings({"Development", "Production"}));
  profile.entitlements.set("com.apple.developer.icloud-container-identifiers",
                           strings({"iCloud.a"}));
  plist::Value source = plist::makeDict();
  source.set("application-identifier",
             plist::makeString("PREFIX9999.org.a.app"));
  source.set("get-task-allow", boolean(true));
  source.set("aps-environment", plist::makeString("development"));
  source.set("com.apple.developer.icloud-container-identifiers",
             strings({"iCloud.a"}));
  const Result result = exportWith(&profile, source, /*debugging=*/false);
  CHECK(result.ok);
  CHECK(!result.value["get-task-allow"].boolean);
  CHECK_EQ(result.value["aps-environment"].string, "production");
  CHECK_EQ(result.value["com.apple.developer.icloud-container-environment"]
               .string,
           "Production");

  // Push is not added to an app that does not ask for it.
  CHECK(exportWith(&profile, plist::makeDict(), false)
            .value["aps-environment"]
            .type == plist::Value::NONE);
}

TEST("an export keeps the application identifier prefix") {
  const profile::Profile profile = makeProfile(false);
  plist::Value source = plist::makeDict();
  source.set("application-identifier",
             plist::makeString("OTHER00000.org.a.app"));
  const Result result = exportWith(&profile, source, false);
  CHECK(!result.ok);
  CHECK_CONTAINS(result.error, "OTHER00000.org.a.app");
  CHECK_CONTAINS(result.error, "PREFIX9999.org.a.app");
}

TEST("a macOS export without a profile") {
  plist::Value source = plist::makeDict();
  source.set("com.apple.security.app-sandbox", boolean(true));
  source.set("com.apple.security.get-task-allow", boolean(true));
  Result result = exportWith(nullptr, source, false, /*macOS=*/true);
  CHECK(result.ok);
  CHECK(result.value["com.apple.security.get-task-allow"].type ==
        plist::Value::NONE);
  CHECK(exportWith(nullptr, source, true, true)
            .value["com.apple.security.get-task-allow"]
            .boolean);
  source.set("com.apple.developer.team-identifier",
             plist::makeString("TEAM123456"));
  CHECK(!exportWith(nullptr, source, false, true).ok);
}
