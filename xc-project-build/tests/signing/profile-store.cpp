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

#include "signing/profile-store.h"
#include "signing/provider.h"

#include <unistd.h>
#include <sys/stat.h>
#include <ctime>

#include "common/base/util/file.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/profiles.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// The test PKI and its root as the only one that profiles may end at.
struct Fixture {
  Fixture() : pki(harness::makeApplePKI()) {
    harness::runOpenSSL({"x509", "-in", pki + "/root.pem", "-outform", "DER",
                         "-out", pki + "/root.der"});
    util::Bytes root;
    REQUIRE(util::readFile(pki + "/root.der", root));
    trust.roots.push_back(root);
  }

  std::string add(const std::string &file,
                  const std::vector<std::string> &options) {
    std::vector<std::string> all = options;
    all.insert(all.end(), {"--certificate", pki + "/development.pem"});
    return harness::makeProfile(pki, file, all);
  }

  signing::ProfileStore load(const std::vector<std::string> &paths) {
    signing::ProfileStore store;
    std::string error;
    REQUIRE(signing::loadProfiles(paths, {}, trust,
                                  static_cast<int64_t>(time(nullptr)), store,
                                  error));
    return store;
  }

  std::string pki;
  profile::TrustSettings trust;
};

signing::ProfileRequest request() {
  signing::ProfileRequest wanted;
  wanted.sdkPlatform = "iphoneos";
  wanted.bundleID = "com.example.app";
  wanted.team = "TEAM123456";
  wanted.now = static_cast<int64_t>(time(nullptr));
  return wanted;
}

std::vector<std::string> options(const std::string &name,
                                 const std::string &uuid,
                                 const std::string &days) {
  return {"--platform",  "iOS",  "--name",    name, "--uuid", uuid,
          "--created",   days,   "--app-id",  "com.example.*",
          "--development"};
}

} // unnamed namespace

TEST("the newest matching profile is selected") {
  Fixture f;
  f.add("a.mobileprovision", options("Old", "AAAA", "10"));
  f.add("b.mobileprovision", options("New", "BBBB", "1"));
  f.add("c.mobileprovision",
        {"--platform", "iOS", "--name", "Other", "--app-id",
         "org.other"});
  const signing::ProfileStore store = f.load({ut::tmpDir()});
  profile::Profile selected;
  std::string error;
  CHECK_EQ(signing::selectProfile(store, request(), selected, error),
           signing::PROFILE_FOUND);
  CHECK_EQ(selected.name, "New");

  signing::ProfileRequest wanted = request();
  wanted.bundleID = "org.none";
  CHECK_EQ(signing::selectProfile(store, wanted, selected, error),
           signing::PROFILE_NONE);
}

TEST("a profile by specifier or UUID") {
  Fixture f;
  f.add("a.mobileprovision", options("Old", "AAAA", "10"));
  f.add("b.mobileprovision", options("New", "BBBB", "1"));
  const signing::ProfileStore store = f.load({ut::tmpDir()});
  profile::Profile selected;
  std::string error;

  for (const char *specifier : {"Old", "aaaa", "TEAM123456/Old"}) {
    signing::ProfileRequest wanted = request();
    wanted.specifier = specifier;
    CHECK_EQ(signing::selectProfile(store, wanted, selected, error),
             signing::PROFILE_FOUND);
    CHECK_EQ(selected.name, "Old");
  }

  signing::ProfileRequest wanted = request();
  wanted.uuid = "CCCC";
  CHECK_EQ(signing::selectProfile(store, wanted, selected, error),
           signing::PROFILE_ERROR);
  CHECK_CONTAINS(error, "No installed provisioning profile matches");

  wanted = request();
  wanted.specifier = "Old";
  wanted.uuid = "BBBB";
  CHECK_EQ(signing::selectProfile(store, wanted, selected, error),
           signing::PROFILE_ERROR);
  CHECK_CONTAINS(error, "name different provisioning profiles");

  wanted = request();
  wanted.specifier = "Old";
  wanted.bundleID = "org.none";
  CHECK_EQ(signing::selectProfile(store, wanted, selected, error),
           signing::PROFILE_ERROR);
  CHECK_CONTAINS(error, "does not match the bundle identifier org.none");

  wanted = request();
  wanted.specifier = "Old";
  wanted.sdkPlatform = "macosx";
  CHECK_EQ(signing::selectProfile(store, wanted, selected, error),
           signing::PROFILE_ERROR);
  CHECK_CONTAINS(error, "is not for this platform");
}

TEST("unusable files are listed, not used") {
  Fixture f;
  f.add("expired.mobileprovision",
        {"--platform", "iOS", "--name", "Expired", "--app-id",
         "com.example.app", "--created", "20", "--days", "10"});
  ut::writeFile(ut::tmpDir() + "/broken.mobileprovision", "not a profile");
  const signing::ProfileStore store = f.load({ut::tmpDir()});
  REQUIRE(store.rejected.size() == 1);
  CHECK_CONTAINS(store.rejected.front(), "broken.mobileprovision: ");

  profile::Profile selected;
  std::string error;
  CHECK_EQ(signing::selectProfile(store, request(), selected, error),
           signing::PROFILE_NONE);
  signing::ProfileRequest wanted = request();
  wanted.specifier = "Expired";
  CHECK_EQ(signing::selectProfile(store, wanted, selected, error),
           signing::PROFILE_ERROR);
  CHECK_CONTAINS(error, "has expired");

  signing::ProfileStore none;
  CHECK(!signing::loadProfiles({ut::tmpDir() + "/absent"}, {}, f.trust, 0,
                               none, error));
  CHECK_CONTAINS(error, "no such provisioning profile or directory");
}

TEST("expiry, another team and unusable files") {
  Fixture f;
  f.add("a.mobileprovision", options("Old", "AAAA", "10"));
  REQUIRE(mkfifo((ut::tmpDir() + "/fifo.mobileprovision").c_str(), 0600) ==
          0);
  REQUIRE(ut::writeFile(ut::tmpDir() + "/large.mobileprovision", ""));
  REQUIRE(truncate((ut::tmpDir() + "/large.mobileprovision").c_str(),
                   static_cast<off_t>(1) << 40) == 0);
  const signing::ProfileStore store = f.load({ut::tmpDir()});
  CHECK_EQ(store.rejected.size(), 2u);
  REQUIRE(store.profiles.size() == 1);
  profile::Profile selected;
  std::string error;

  signing::ProfileRequest wanted = request();
  wanted.now = store.profiles.front().expires - 1;
  CHECK_EQ(signing::selectProfile(store, wanted, selected, error),
           signing::PROFILE_FOUND);
  wanted.now = store.profiles.front().expires;
  CHECK_EQ(signing::selectProfile(store, wanted, selected, error),
           signing::PROFILE_NONE);

  // The team of the specifier against DEVELOPMENT_TEAM.
  wanted = request();
  wanted.team = "OTHER99999";
  wanted.specifier = "TEAM123456/Old";
  CHECK_EQ(signing::selectProfile(store, wanted, selected, error),
           signing::PROFILE_ERROR);
  CHECK_CONTAINS(error, "but DEVELOPMENT_TEAM is OTHER99999");
}

TEST("the profile of a copied bundle") {
  Fixture f;
  std::vector<std::string> all = options("Ext", "AAAA", "1");
  all.insert(all.end(), {"--device", "0001"});
  f.add("embedded.mobileprovision", all);
  const std::string bundle = ut::tmpDir() + "/E.appex";
  REQUIRE(ut::makeDirs(bundle));
  std::string data;
  REQUIRE(ut::readFile(ut::tmpDir() + "/embedded.mobileprovision", data));
  REQUIRE(ut::writeFile(bundle + "/embedded.mobileprovision", data));
  const int64_t now = static_cast<int64_t>(time(nullptr));
  std::string error;
  // The profile has no certificate of the identity.
  CHECK(!signing::checkEmbeddedProfile(bundle, true, "00", f.trust, now,
                                       error));
  CHECK_CONTAINS(error, "cannot be signed again");
  CHECK(signing::checkEmbeddedProfile(bundle, false, "", f.trust, now,
                                      error));
  // Also a profile that stays with its signature must not have expired.
  profile::Profile read;
  util::Bytes bytes(data.begin(), data.end());
  REQUIRE(profile::read(bytes, f.trust, now, read, error));
  CHECK(!signing::checkEmbeddedProfile(bundle, false, "", f.trust,
                                       read.expires, error));
  CHECK_CONTAINS(error, "has expired");
  // A bundle without a profile has nothing to check.
  CHECK(signing::checkEmbeddedProfile(ut::tmpDir() + "/none", true, "00",
                                      f.trust, now, error));
}

TEST("a product and its extensions need a device in common") {
  Fixture f;
  const std::string app = ut::tmpDir() + "/A.app";
  const auto embed = [&](const std::string &dir,
                         const std::vector<std::string> &devices) {
    std::vector<std::string> all = options("P", "AAAA", "1");

    for (const std::string &device : devices)
      all.insert(all.end(), {"--device", device});

    const std::string file = f.add("p.mobileprovision", all);
    std::string data;
    REQUIRE(ut::readFile(file, data));
    REQUIRE(ut::makeDirs(app + dir));
    REQUIRE(ut::writeFile(app + dir + "/embedded.mobileprovision", data));
  };
  const int64_t now = static_cast<int64_t>(time(nullptr));
  std::string error;
  const auto check = [&](const std::vector<std::string> &main,
                         const std::vector<std::string> &watch) {
    error.clear();
    return signing::checkProductDevices(app, main, watch, f.trust, now,
                                        error);
  };

  embed("", {"A", "B"});
  CHECK(!signing::hasNestedProfile(app));
  embed("/PlugIns/One.appex", {"A"});
  CHECK(signing::hasNestedProfile(app));
  // The watch app is for other devices.
  embed("/Watch/W.app", {"W"});
  CHECK(check({"A"}, {"W"}));
  CHECK(!check({"B"}, {}));
  CHECK_CONTAINS(error, "doesn't include the device B");
  CHECK(!check({}, {"X"}));
  embed("/PlugIns/Two.appex", {"B"});
  CHECK(!check({}, {}));
  CHECK_CONTAINS(error, "no device in common");
}

TEST("a destination counts for its platform only") {
  Fixture f;
  signing::Provider provider({}, f.trust, 0, false);
  provider.destinations = {{"watchos", "W"}, {"iphoneos", "I"}, {"", "A"}};
  CHECK_EQ(provider.getDestinationDevices("iphoneos").size(), 2u);
  CHECK_EQ(provider.getDestinationDevices("watchos").size(), 1u);
  CHECK_EQ(provider.getDestinationDevices("appletvos").size(), 1u);
}
