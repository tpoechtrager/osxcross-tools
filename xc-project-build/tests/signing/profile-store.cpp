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
