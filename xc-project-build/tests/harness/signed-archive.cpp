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

#include "harness/signed-archive.h"

#include "common/base/plist/plist.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/profiles.h"
#include "exporting/codesign.h"
#include "harness/archive.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

SignedArchive::SignedArchive(bool mac)
    : macOS(mac), pki(makeApplePKI()), keys(ut::tmpDir() + "/keys"),
      profiles(ut::tmpDir() + "/profiles"),
      path(writeArchive(mac ? "arm64-exe" : "arm64-ios", mac)),
      work(ut::tmpDir() + "/work") {
  REQUIRE(ut::makeDirs(keys));
  REQUIRE(ut::makeDirs(profiles));
  REQUIRE(ut::makeDirs(work));

  std::vector<std::string> kinds = {"development", "distribution"};

  if (macOS)
    kinds.insert(kinds.end(), {"developer-id", "mac-installer"});

  for (const std::string &kind : kinds) {
    std::string identity;
    REQUIRE(ut::readFile(pki + "/" + kind + "-identity.pem", identity));
    REQUIRE(ut::writeFile(keys + "/" + kind + ".pem", identity, 0600));
  }

  runOpenSSL({"x509", "-in", pki + "/root.pem", "-outform", "DER", "-out",
              pki + "/root.der"});

  if (macOS) {
    addProfile("dev", "org.example.*", "development",
               {"--development", "--device", "0001"});
    addProfile("store", "org.example.a", "distribution", {});
    sign(app(), "");
    return;
  }

  writeBundle(app() + "/PlugIns/S.appex", "org.example.a.s", "arm64-ios");
  writeBundle(app() + "/Frameworks/F.framework", "org.example.f",
              "arm64-dylib");
  addProfile("dev", "org.example.*", "development",
             {"--development", "--device", "0001"});
  addProfile("adhoc", "org.example.*", "distribution", {"--device", "0001"});
  addProfile("store", "org.example.a", "distribution", {});
  addProfile("store.s", "org.example.a.s", "distribution", {});
  addProfile("wildstore", "org.example.*", "distribution", {});
  sign(app() + "/Frameworks/F.framework", "");
  sign(app() + "/PlugIns/S.appex", writeEntitlements("org.example.a.s"));
  sign(app(), writeEntitlements("org.example.a"));
}

std::string SignedArchive::app() const {
  return path + "/Products/Applications/A.app";
}

void SignedArchive::addProfile(const std::string &name,
                               const std::string &appID,
                               const std::string &kind,
                               const std::vector<std::string> &options) {
  std::vector<std::string> all = {
      "--platform", macOS ? "OSX" : "iOS", "--name",        name,
      "--app-id",   appID, "--certificate", pki + "/" + kind + ".pem"};
  all.insert(all.end(), options.begin(), options.end());
  const std::string fileName =
      name + (macOS ? ".provisionprofile" : ".mobileprovision");
  const std::string file = makeProfile(pki, fileName, all);
  std::string data;
  REQUIRE(ut::readFile(file, data));
  REQUIRE(ut::writeFile(profiles + "/" + fileName, data));
}

std::string SignedArchive::writeEntitlements(const std::string &bundleID) {
  plist::Value value = plist::makeDict();
  value.set("application-identifier",
            plist::makeString("TEAM123456." + bundleID));
  value.set("get-task-allow", plist::makeBoolean(true));
  const std::string file = work + "/" + bundleID + ".xcent";
  REQUIRE(ut::writeFile(file, plist::writeXML(value)));
  return file;
}

void SignedArchive::sign(const std::string &file,
                         const std::string &entitlements) {
  std::vector<std::string> args = {"--force",           "--sign",
                                   "Apple Development", "--keychain",
                                   keys,                "--timestamp=none"};

  if (!entitlements.empty())
    args.insert(args.end(), {"--entitlements", entitlements});

  args.push_back(file);
  std::string error;
  exporting::Codesign codesign(UT_CODESIGN, work);
  REQUIRE(codesign.run(args, error));
}

} // namespace harness
