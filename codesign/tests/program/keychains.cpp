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

// Finding the identity of -s in keychains: files and directories,
// --keychain and the default keychain, names, SHA-1 hashes and validity.
// The messages are those of Apple's codesign on macOS 26.

#include <string>

#include "framework/files.h"
#include "framework/test.h"
#include "harness/certificates.h"
#include "harness/openssl.h"
#include "harness/program.h"

namespace {

std::string sha1Of(const std::string &pem) {
  const std::string out = harness::runOpenSSL({"x509", "-in", pem, "-noout",
                                               "-fingerprint", "-sha1"})
                              .out;
  std::string hex;

  for (char c : out.substr(out.find('=') + 1)) {
    if (isxdigit(static_cast<unsigned char>(c)))
      hex += c;
  }

  return hex;
}

// A PKCS#12 file of the leaf of 'pki' and its chain without a password.
std::string writeOpenP12(const harness::TestPKI &pki,
                         const std::string &path) {
  harness::runOpenSSL({"pkcs12", "-export", "-inkey", pki.leafKey, "-in",
                       pki.leafPEM, "-certfile", pki.dir + "/chain.pem",
                       "-out", path, "-passout", "pass:"});
  return path;
}

// A second leaf with the same subject as the one of 'pki', from the same
// intermediate; 'options' go to openssl x509 -req.
std::string writeOtherLeaf(const harness::TestPKI &pki,
                           const std::string &name,
                           const std::vector<std::string> &options) {
  const std::string d = pki.dir + "/";
  harness::generateKey("ec:P-256", d.substr(ut::tmpDir().size() + 1) + name +
                                       ".key");
  harness::runOpenSSL({"req", "-new", "-key", d + name + ".key", "-out",
                       d + name + ".csr", "-subj",
                       "/CN=Developer ID Application: Test (TEAM123456)"
                       "/OU=TEAM123456/O=Test/C=US"});
  std::vector<std::string> command = {
      "x509", "-req", "-in", d + name + ".csr", "-CA", pki.intermediatePEM,
      "-CAkey", d + "int.key", "-set_serial", "9", "-out", d + name + ".pem"};
  command.insert(command.end(), options.begin(), options.end());
  harness::runOpenSSL(command);
  return d + name;
}

} // unnamed namespace

TEST("a keychain file and a keychain directory") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string p12 = writeOpenP12(pki, ut::tmpDir() + "/open.p12");

  ut::RunResult result = harness::runCodesign(
      {"-s", "Developer ID Application", "--keychain", p12, path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");

  // The key, the certificate in DER as Apple hands it out, and the
  // issuers in separate files; other files are ignored.
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  std::string key, chain;
  REQUIRE(ut::readFile(pki.leafKey, key));
  REQUIRE(ut::readFile(pki.dir + "/chain.pem", chain));
  REQUIRE(ut::writeFile(dir + "/leaf.KEY", key));
  REQUIRE(ut::writeFile(dir + "/chain.pem", chain));
  REQUIRE(ut::writeFile(dir + "/README", "not a key"));
  harness::runOpenSSL({"x509", "-in", pki.leafPEM, "-outform", "DER", "-out",
                       dir + "/leaf.cer"});

  result = harness::runCodesign(
      {"-f", "-s", "developer id", "--keychain", dir, path});
  CHECK_EQ(result.exitCode, 0);
  result = harness::runCodesign({"-dvv", path});
  CHECK_CONTAINS(result.err,
                 "Authority=Developer ID Application: Test (TEAM123456)\n"
                 "Authority=Test Developer ID CA\n"
                 "Authority=Test Root CA\n");

  // The same identity in two files is one identity.
  REQUIRE(ut::writeFile(dir + "/copy.pem", key));
  result = harness::runCodesign(
      {"-f", "-s", "Developer", "--keychain", dir, "--keychain", p12, path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": replacing existing signature\n");
}

TEST("the default keychain") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");

  // Without XDG_CONFIG_HOME: ~/.config/osxcross/keychains (HOME is the
  // directory of the test).
  REQUIRE(ut::makeDirs(ut::tmpDir() + "/.config/osxcross/keychains"));
  writeOpenP12(pki, ut::tmpDir() + "/.config/osxcross/keychains/a.p12");
  ut::RunResult result = harness::runCodesign({"-s", "Developer ID", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");

  REQUIRE(ut::makeDirs(ut::tmpDir() + "/xdg/osxcross/keychains"));
  result = harness::runCodesign(
      {"-f", "-s", "Developer ID", path},
      {"XDG_CONFIG_HOME=" + ut::tmpDir() + "/xdg"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "Developer ID: no identity found\n");

  writeOpenP12(pki, ut::tmpDir() + "/xdg/osxcross/keychains/b.p12");
  result = harness::runCodesign(
      {"-f", "-s", "Developer ID", path},
      {"XDG_CONFIG_HOME=" + ut::tmpDir() + "/xdg"});
  CHECK_EQ(result.exitCode, 0);

  // --keychain replaces the default keychain; the variables of earlier
  // versions are ignored.
  result = harness::runCodesign(
      {"-f", "-s", "Developer ID", "--keychain", pki.rootPEM, path},
      {"OSXCROSS_CODESIGN_KEYCHAIN=" + pki.identityPEM});
  CHECK_EQ(result.err, "Developer ID: no identity found\n");

  result = harness::runCodesign({"-f", "-s", "Developer ID", "--keychain",
                                 ut::tmpDir() + "/missing", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, ut::tmpDir() + "/missing: cannot read the keychain\n");
}

TEST("names and SHA-1 hashes") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string sha1 = sha1Of(pki.leafPEM);
  std::string lower = sha1;

  for (char &c : lower)
    c = static_cast<char>(tolower(c));

  for (const std::string &name :
       {std::string("Developer ID Application: Test (TEAM123456)"),
        std::string("APPLICATION: test"), sha1, lower}) {
    ut::Context context(name);
    const ut::RunResult result = harness::runCodesign(
        {"-f", "-s", name, "--keychain", pki.identityPEM, path});
    CHECK_EQ(result.exitCode, 0);
  }

  // Apple's codesign takes a hash only in full.
  for (const std::string &name : {sha1.substr(0, 20), std::string("Nobody"),
                                  std::string("Test Root CA")}) {
    ut::Context context(name);
    const ut::RunResult result = harness::runCodesign(
        {"-f", "-s", name, "--keychain", pki.identityPEM, path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, name + ": no identity found\n");
  }
}

TEST("ambiguous names") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string other = writeOtherLeaf(pki, "other", {"-days", "30"});
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  std::string a, b;
  REQUIRE(ut::readFile(pki.identityPEM, a));
  REQUIRE(ut::readFile(other + ".key", b));
  REQUIRE(ut::writeFile(dir + "/a.pem", a));
  REQUIRE(ut::writeFile(dir + "/b.pem", b));
  REQUIRE(ut::readFile(other + ".pem", b));
  REQUIRE(ut::writeFile(dir + "/c.pem", b));

  const ut::RunResult result = harness::runCodesign(
      {"-s", "Test (TEAM", "--keychain", dir, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "Test (TEAM: ambiguous (matches \"Developer ID "
                       "Application: Test (TEAM123456)\" and \"Developer ID "
                       "Application: Test (TEAM123456)\" in " +
                           dir + ")\n");

  // Each one by its hash.
  CHECK_EQ(harness::runCodesign({"-s", sha1Of(other + ".pem"), "--keychain",
                                 dir, path})
               .exitCode,
           0);
}

TEST("certificates that have expired or are not valid yet are left out") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string openssl = harness::requireOpenSSL();
  const ut::RunResult probe = ut::runProcess(
      {openssl, "x509", "-help"}, {"PATH=/usr/bin:/bin"});

  if (probe.err.find("-not_after") == std::string::npos)
    SKIP("openssl x509 has no -not_before and -not_after (OpenSSL 3.4)");

  for (const char *period : {"expired", "future"}) {
    ut::Context context(period);
    const bool expired = std::string(period) == "expired";
    const std::string leaf = writeOtherLeaf(
        pki, period,
        {"-not_before", expired ? "20200101000000Z" : "20990101000000Z",
         "-not_after", expired ? "20210101000000Z" : "21000101000000Z"});
    const std::string dir = ut::tmpDir() + "/" + period;
    REQUIRE(ut::makeDirs(dir));
    std::string key, certificate, chain;
    REQUIRE(ut::readFile(leaf + ".key", key));
    REQUIRE(ut::readFile(leaf + ".pem", certificate));
    REQUIRE(ut::readFile(pki.dir + "/chain.pem", chain));
    REQUIRE(ut::writeFile(dir + "/id.pem", key + certificate + chain));

    for (const std::string &name :
         {std::string("Developer ID"), sha1Of(leaf + ".pem")}) {
      const ut::RunResult result =
          harness::runCodesign({"-f", "-s", name, "--keychain", dir, path});
      CHECK_EQ(result.exitCode, 1);
      CHECK_EQ(result.err, name + ": no identity found\n");
    }

    // A valid identity with the same name next to it is not ambiguous.
    REQUIRE(ut::writeFile(dir + "/valid.pem", [&] {
      std::string valid;
      REQUIRE(ut::readFile(pki.identityPEM, valid));
      return valid;
    }()));
    CHECK_EQ(harness::runCodesign(
                 {"-f", "-s", "Developer ID", "--keychain", dir, path})
                 .exitCode,
             0);
  }
}

TEST("a PKCS#12 file with a password without a terminal") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");

  ut::RunResult result = harness::runCodesign(
      {"-s", "Developer ID", "--keychain", pki.identityP12, path},
      {"OSXCROSS_CODESIGN_PASSWORD=secret"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, pki.identityP12 +
                           ": the PKCS#12 file has a password; store the "
                           "identity without a password or as PEM\n");

  result = harness::runCodesign({"-s", pki.identityP12, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, ": the PKCS#12 file has a password");

  // Files with a password are opened only if the others have no match.
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  std::string p12;
  REQUIRE(ut::readFile(pki.identityP12, p12));
  REQUIRE(ut::writeFile(dir + "/locked.p12", p12));
  writeOpenP12(pki, dir + "/open.p12");
  result = harness::runCodesign(
      {"-s", "Developer ID", "--keychain", dir, path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
}
