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

#include <sys/stat.h>
#include "common/tests/harness/openssl.h"
#include "common/base/util/text.h"
#include "signing/identity.h"

#include "common/base/util/file.h"
#include "common/crypto/x509/x509.h"
#include "common/tests/harness/certificates.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

struct Fixture {
  Fixture() : pki(harness::makeApplePKI()), keys(ut::tmpDir() + "/keys") {
    REQUIRE(ut::makeDirs(keys));
    profile.name = "P";
    request.profile = &profile;
    request.keychains = {keys};
  }

  void addCertificate(const std::string &kind) {
    std::string pem;
    REQUIRE(ut::readFile(pki + "/" + kind + ".pem", pem));
    std::vector<std::pair<std::string, util::Bytes>> blocks;
    std::string error;
    REQUIRE(x509::parsePEM(pem, blocks, error));
    profile.certificates.push_back(blocks.front().second);
  }

  void addKey(const std::string &kind) {
    std::string pem;
    REQUIRE(ut::readFile(pki + "/" + kind + "-identity.pem", pem));
    const std::string file = keys + "/" + kind + ".pem";
    REQUIRE(ut::writeFile(file, pem, 0600));
    struct stat info;
    REQUIRE(stat(file.c_str(), &info) == 0);
    CHECK_EQ(info.st_mode & 0777, 0600u);
  }

  // The SHA-1 of the certificate of a kind, as openssl computes it.
  std::string fingerprint(const std::string &kind) {
    const ut::RunResult result = harness::runOpenSSL(
        {"x509", "-in", pki + "/" + kind + ".pem", "-noout", "-fingerprint",
         "-sha1"});
    const size_t start = result.out.find('=');
    REQUIRE(result.exitCode == 0 && start != std::string::npos);
    std::string hex;

    for (size_t i = start + 1; i < result.out.size(); ++i) {
      if (std::isxdigit(static_cast<unsigned char>(result.out[i])))
        hex += result.out[i];
    }

    return util::asciiLower(hex);
  }

  std::string resolve(const std::string &selector) {
    std::string argument, found, error;
    request.selector = selector;

    if (!signing::resolveIdentity(request, argument, found, error))
      return error;

    CHECK_EQ(argument == selector ? argument : util::asciiLower(argument),
             argument == selector ? selector : util::asciiLower(found));
    return argument == selector ? argument : util::asciiLower(argument);
  }

  std::string pki, keys;
  profile::Profile profile;
  signing::IdentityRequest request;
};

} // unnamed namespace

TEST("one of the profile's certificates") {
  Fixture f;
  f.addCertificate("development");
  f.addCertificate("distribution");
  f.addKey("development");
  f.addKey("distribution");
  f.addKey("developer-id");

  CHECK_EQ(f.resolve("Apple Development"), f.fingerprint("development"));
  CHECK_EQ(f.resolve("iPhone Developer"), f.fingerprint("development"));
  CHECK_EQ(f.resolve("Apple Distribution"), f.fingerprint("distribution"));
  CHECK_EQ(f.resolve(f.fingerprint("distribution")),
           f.fingerprint("distribution"));
  CHECK_CONTAINS(f.resolve("Developer ID Application"),
                 "doesn't include signing certificate");
  CHECK_CONTAINS(f.resolve("Nobody"), "doesn't include signing certificate");

  const std::string file = f.pki + "/development-identity.pem";
  CHECK_EQ(f.resolve(file), file);
  CHECK_CONTAINS(f.resolve(f.pki + "/developer-id-identity.pem"),
                 "doesn't include the signing certificate");
}

TEST("a certificate without its key") {
  Fixture f;
  f.addCertificate("development");
  f.addKey("distribution");
  CHECK_CONTAINS(f.resolve("Apple Development"), "have no private key");
}

TEST("the keychains of the codesign flags") {
  CHECK(signing::getKeychains({"--timestamp=none", "--keychain", "a",
                               "--keychain=b", "--keychain"}) ==
        std::vector<std::string>({"a", "b"}));
}

TEST("the team of the certificate") {
  Fixture f;
  f.addCertificate("development");
  f.addKey("development");
  f.request.team = "TEAM123456";
  CHECK_EQ(f.resolve("Apple Development"), f.fingerprint("development"));
  f.request.team = "OTHER99999";
  CHECK_CONTAINS(f.resolve("Apple Development"), "is not of the team");
}

TEST("flags that override what a profile decides") {
  for (const char *flag :
       {"--sign", "-s", "-fs", "--sig=-", "--identifier", "-i",
        "--entitlements=x", "--preserve-metadata", "--remove-signature",
        "--preserve-metadata=flags,ent", "--preserve-metadata=r",
        "--force-library-entitlements", "-d", "--prefix"}) {
    ut::Context context(flag);
    CHECK_EQ(signing::findOverridingFlag({"--force", flag, "value"}), flag);
  }

  const std::vector<std::string> allowed = {
      "--force",          "--deep",    "--der",       "--file-list",
      "-s",               "--keychain", "-s",         "-o",
      "runtime",          "--options", "-i",          "--timestamp=none",
      "-v",               "-r",        "--sign",      "--requirements=x",
      "--preserve-metadata=flags,run"};
  CHECK_EQ(signing::findOverridingFlag(allowed), "");
}
