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

#include "exporting/sign.h"

#include <ctime>

#include "common/base/util/file.h"
#include "exporting/tree.h"
#include "common/tests/harness/macho-fixtures.h"
#include "harness/archive.h"
#include "harness/signed-archive.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

struct Fixture : harness::SignedArchive {
  explicit Fixture(bool macOS = false) : harness::SignedArchive(macOS) {}

  // Signs a copy of the app of the archive for the method.
  bool run(const std::string &method,
           const std::map<std::string, std::string> &mapping,
           const std::string &certificate = std::string()) {
    exporting::SignRequest request;
    if (!exporting::openArchive(path, request.archive, error))
      FAIL(error);
    request.app = ut::tmpDir() + "/copy/A.app";
    ut::removeAll(ut::tmpDir() + "/copy");
    REQUIRE(ut::makeDirs(ut::tmpDir() + "/copy"));
    REQUIRE(
        exporting::copyApp(request.archive.app, request.app, error));
    plist::Value options = plist::makeDict();
    options.set("method", plist::makeString(method));
    std::vector<std::string> warnings;
    REQUIRE(exporting::parseExportOptions(options, macOS, request.options,
                                          warnings, error));
    request.options.profiles = mapping;
    request.options.signingCertificate = certificate;
    request.profilePaths = {profiles};
    util::Bytes root;
    REQUIRE(util::readFile(pki + "/root.der", root));
    request.trust.roots.push_back(root);
    request.now = static_cast<int64_t>(time(nullptr));
    request.codesign = UT_CODESIGN;
    request.timestamps = false; // never ask Apple
    request.work = work;
    request.keychains = {keys};
    return exporting::signApp(request, result, error);
  }

  std::map<std::string, std::string> both(const std::string &name) {
    return {{"org.example.a", name},
            {"Applications/A.app/PlugIns/S.appex", name}};
  }

  std::map<std::string, std::string> store() {
    return {{"org.example.a", "store"},
            {"Applications/A.app/PlugIns/S.appex", "store.s"}};
  }

  std::string error;
  exporting::SignResult result;
};

} // unnamed namespace

TEST("an export signs for distribution") {
  Fixture f;

  if (!f.run("release-testing", f.both("adhoc")))
    FAIL(f.error);

  REQUIRE(f.result.products.size() == 2);

  for (const exporting::SignedProduct &product : f.result.products) {
    ut::Context context(product.path);
    CHECK_EQ(product.profile.name, "adhoc");
    CHECK(!product.signature.entitlements["get-task-allow"].boolean);
    CHECK(!product.signature.certificate.empty());
    std::string embedded, profile;
    CHECK(ut::readFile(product.path + "/embedded.mobileprovision", embedded));
    CHECK(ut::readFile(f.profiles + "/adhoc.mobileprovision", profile));
    CHECK(embedded == profile);
  }

  // The archive is as it was.
  exporting::Signature signature;
  std::string error;
  exporting::Codesign codesign(UT_CODESIGN, f.work);
  const std::string app = f.app();
  REQUIRE(codesign.read(app, signature, error));
  CHECK(signature.entitlements["get-task-allow"].boolean);
  CHECK(!util::pathExists(app + "/embedded.mobileprovision"));
}

TEST("an export for debugging and for the App Store") {
  Fixture f;

  if (!f.run("debugging", f.both("dev")))
    FAIL(f.error);

  CHECK(f.result.products.back()
            .signature.entitlements["get-task-allow"]
            .boolean);

  if (!f.run("app-store-connect", f.store()))
    FAIL(f.error);

  CHECK(!f.result.products.back()
             .signature.entitlements["get-task-allow"]
             .boolean);
}

TEST("exports that fail before anything is signed") {
  Fixture f;
  CHECK(!f.run("release-testing", {{"org.example.a", "adhoc"}}));
  CHECK_CONTAINS(f.error, "\"S.appex\" requires a provisioning profile.");
  CHECK(!f.run("release-testing", f.both("store")));
  CHECK_CONTAINS(f.error, "No \"iOS Ad Hoc\" profiles for team "
                          "'TEAM123456' matching 'store' are installed.");
  std::map<std::string, std::string> mapping = f.both("adhoc");
  mapping["org.example.typo"] = "adhoc";
  CHECK(!f.run("release-testing", mapping));
  CHECK_CONTAINS(f.error, "'org.example.typo'");
  CHECK(!f.run("app-store-connect", f.store(), "-"));
  CHECK_CONTAINS(f.error, "needs a certificate");
  CHECK(!f.run("release-testing", f.both("adhoc"), "-"));
  CHECK_CONTAINS(f.error, "requires a provisioning profile");
  CHECK(!f.run("release-testing", f.both("adhoc"), "Apple Development"));
  CHECK_CONTAINS(f.error, "doesn't include signing certificate");
}

TEST("an archive whose code was changed is not signed again") {
  Fixture f;
  const std::string app = f.app();
  std::string code;
  REQUIRE(ut::readFile(app + "/A", code));
  code[code.size() / 2] ^= 1;
  REQUIRE(ut::writeFile(app + "/A", code, 0755));
  CHECK(!f.run("release-testing", f.both("adhoc")));
  CHECK_CONTAINS(f.error, "codesign failed");
}

TEST("an App Store export needs explicit application identifiers") {
  Fixture f;
  CHECK(!f.run("app-store-connect", f.both("wildstore")));
  CHECK_CONTAINS(f.error, "No \"iOS App Store\" profiles");
}

TEST("the app and its extension need a device in common") {
  Fixture f;
  f.addProfile("other", "org.example.a.s", "distribution",
               {"--device", "0002"});
  CHECK(!f.run("release-testing",
               {{"org.example.a", "adhoc"}, {"org.example.a.s", "other"}}));
  CHECK_CONTAINS(f.error, "no device in common");
}

TEST("all code is signed with one identity") {
  Fixture f;
  std::string identity;
  REQUIRE(ut::readFile(f.pki + "/iphone-distribution-identity.pem",
                       identity));
  REQUIRE(ut::writeFile(f.keys + "/iphone.pem", identity, 0600));

  // Both certificates have this text; the profiles have only one of them.
  if (!f.run("release-testing", f.both("adhoc"), "Test Org"))
    FAIL(f.error);

  exporting::Codesign codesign(UT_CODESIGN, f.work);
  const std::string app = f.result.products.back().path;
  exporting::Signature framework;
  std::string error;
  REQUIRE(codesign.read(app + "/Frameworks/F.framework", framework, error));
  CHECK(framework.certificate ==
        f.result.products.back().signature.certificate);
}

TEST("teams that contradict each other") {
  Fixture f;
  std::string info;
  REQUIRE(ut::readFile(f.path + "/Info.plist", info));
  info.replace(info.find("TEAM123456"), 10, "OTHER99999");
  REQUIRE(ut::writeFile(f.path + "/Info.plist", info));
  CHECK(!f.run("release-testing", f.both("adhoc")));
  CHECK_CONTAINS(f.error, "The archive names the team OTHER99999");
}

TEST("a partly signed executable is not exported") {
  Fixture f(/*macOS=*/true);
  const std::string executable = f.app() + "/Contents/MacOS/A";
  const util::Bytes intel = harness::readMachO("x86_64-exe");
  const util::Bytes arm = harness::readMachO("arm64-exe");
  std::string signedArm;
  REQUIRE(ut::readFile(executable, signedArm));
  const std::string file = f.work + "/intel";
  REQUIRE(ut::writeFile(file, std::string(intel.begin(), intel.end()), 0755));
  f.sign(file, "");
  std::string signedIntel;
  REQUIRE(ut::readFile(file, signedIntel));

  for (const std::string &code :
       {harness::combine(signedArm, std::string(intel.begin(), intel.end())),
        harness::combine(std::string(arm.begin(), arm.end()), signedIntel)}) {
    REQUIRE(ut::writeFile(executable, code, 0755));
    CHECK(!f.run("debugging", {}));
    CHECK_CONTAINS(f.error, "only some of the architectures are signed");
  }
}

TEST("an older profile of the name is taken if the newest cannot be used") {
  Fixture f;
  f.addProfile("newer", "org.example.*", "iphone-distribution",
               {"--name", "adhoc", "--device", "0001", "--created", "0"});
  f.addProfile("adhoc", "org.example.*", "distribution",
               {"--device", "0001", "--created", "5"});

  if (!f.run("release-testing", f.both("adhoc")))
    FAIL(f.error);
}

TEST("the certificate of the kind of the method is taken") {
  Fixture f(/*macOS=*/true);

  // The name is also in other certificates.
  if (!f.run("developer-id", {}, "Test Org"))
    FAIL(f.error);
}
