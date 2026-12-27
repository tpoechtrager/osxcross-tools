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
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/profiles.h"
#include "exporting/tree.h"
#include "harness/archive.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// An archive signed for development, with an extension and a framework, the
// identities and the profiles of both purposes.
struct Fixture {
  Fixture()
      : pki(harness::makeApplePKI()), keys(ut::tmpDir() + "/keys"),
        profiles(ut::tmpDir() + "/profiles"),
        archivePath(harness::writeArchive()),
        work(ut::tmpDir() + "/work") {
    REQUIRE(ut::makeDirs(keys));
    REQUIRE(ut::makeDirs(profiles));
    REQUIRE(ut::makeDirs(work));

    for (const char *kind : {"development", "distribution"}) {
      std::string identity;
      REQUIRE(ut::readFile(pki + "/" + kind + "-identity.pem", identity));
      REQUIRE(ut::writeFile(keys + "/" + kind + ".pem", identity));
    }

    harness::runOpenSSL({"x509", "-in", pki + "/root.pem", "-outform", "DER",
                         "-out", pki + "/root.der"});
    const std::string app = archivePath + "/Products/Applications/A.app";
    harness::writeBundle(app + "/PlugIns/S.appex", "org.example.a.s",
                         "arm64-ios");
    harness::writeBundle(app + "/Frameworks/F.framework", "org.example.f",
                         "arm64-dylib");
    addProfile("dev", "org.example.*", "development", {"--development",
                                                       "--device", "0001"});
    addProfile("adhoc", "org.example.*", "distribution", {"--device", "0001"});
    addProfile("store", "org.example.*", "distribution", {});
    sign(app + "/Frameworks/F.framework", "");
    sign(app + "/PlugIns/S.appex", entitlements("org.example.a.s"));
    sign(app, entitlements("org.example.a"));
  }

  void addProfile(const std::string &name, const std::string &appID,
                  const std::string &kind,
                  const std::vector<std::string> &options) {
    std::vector<std::string> all = {
        "--platform", "iOS",  "--name",        name,
        "--app-id",   appID,  "--certificate", pki + "/" + kind + ".pem"};
    all.insert(all.end(), options.begin(), options.end());
    const std::string path =
        harness::makeProfile(pki, name + ".mobileprovision", all);
    std::string data;
    REQUIRE(ut::readFile(path, data));
    REQUIRE(ut::writeFile(profiles + "/" + name + ".mobileprovision", data));
  }

  std::string entitlements(const std::string &bundleID) {
    plist::Value value = plist::makeDict();
    value.set("application-identifier",
              plist::makeString("TEAM123456." + bundleID));
    value.set("get-task-allow", plist::makeBoolean(true));
    const std::string path = work + "/" + bundleID + ".xcent";
    REQUIRE(ut::writeFile(path, plist::writeXML(value)));
    return path;
  }

  void sign(const std::string &path, const std::string &file) {
    std::vector<std::string> args = {"--force",          "--sign",
                                     "Apple Development", "--keychain",
                                     keys,               "--timestamp=none"};

    if (!file.empty())
      args.insert(args.end(), {"--entitlements", file});

    args.push_back(path);
    std::string error;
    exporting::Codesign codesign(UT_CODESIGN, work);
    REQUIRE(codesign.run(args, error));
  }

  // Signs a copy of the app of the archive for the method.
  bool run(const std::string &method,
           const std::map<std::string, std::string> &mapping,
           const std::string &certificate = std::string()) {
    exporting::SignRequest request;
    REQUIRE(exporting::openArchive(archivePath, request.archive, error));
    request.app = ut::tmpDir() + "/copy/A.app";
    ut::removeAll(ut::tmpDir() + "/copy");
    REQUIRE(ut::makeDirs(ut::tmpDir() + "/copy"));
    REQUIRE(
        exporting::copyApp(request.archive.app, request.app, error));
    plist::Value options = plist::makeDict();
    options.set("method", plist::makeString(method));
    std::vector<std::string> warnings;
    REQUIRE(exporting::parseExportOptions(options, false, request.options,
                                          warnings, error));
    request.options.profiles = mapping;
    request.options.signingCertificate = certificate;
    request.profilePaths = {profiles};
    util::Bytes root;
    REQUIRE(util::readFile(pki + "/root.der", root));
    request.trust.roots.push_back(root);
    request.now = static_cast<int64_t>(time(nullptr));
    request.codesign = UT_CODESIGN;
    request.work = work;
    request.keychains = {keys};
    return exporting::signApp(request, result, error);
  }

  std::map<std::string, std::string> both(const std::string &name) {
    return {{"org.example.a", name},
            {"Applications/A.app/PlugIns/S.appex", name}};
  }

  std::string pki, keys, profiles, archivePath, work, error;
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
  const std::string app = f.archivePath + "/Products/Applications/A.app";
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

  if (!f.run("app-store-connect", f.both("store")))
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
  CHECK(!f.run("app-store-connect", f.both("store"), "-"));
  CHECK_CONTAINS(f.error, "needs a certificate");
  CHECK(!f.run("release-testing", f.both("adhoc"), "-"));
  CHECK_CONTAINS(f.error, "requires a provisioning profile");
  CHECK(!f.run("release-testing", f.both("adhoc"), "Apple Development"));
  CHECK_CONTAINS(f.error, "doesn't include signing certificate");
}

TEST("an archive whose code was changed is not signed again") {
  Fixture f;
  const std::string app = f.archivePath + "/Products/Applications/A.app";
  std::string code;
  REQUIRE(ut::readFile(app + "/A", code));
  code[code.size() / 2] ^= 1;
  REQUIRE(ut::writeFile(app + "/A", code, 0755));
  CHECK(!f.run("release-testing", f.both("adhoc")));
  CHECK_CONTAINS(f.error, "codesign failed");
}
