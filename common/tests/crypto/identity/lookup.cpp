/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/crypto/identity/lookup.h"

#include <cstdio>
#include <cstdlib>

#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

bool isInstaller(const x509::Certificate &leaf) {
  return leaf.commonName.find("Installer") != std::string::npos;
}

identity::LookupPolicy installerPolicy() {
  identity::LookupPolicy policy;
  policy.passwordVariable = "OSXCROSS_TEST_LOOKUP_PASSWORD";
  policy.passwordFileVariable = "OSXCROSS_TEST_LOOKUP_PASSWORD_FILE";
  policy.isEligible = isInstaller;
  policy.ineligibleMessage = "the identity is not an installer identity";
  return policy;
}

// A keychain directory with the identity files of the PKI 'kinds'.
std::string makeKeychain(const std::string &pki,
                         const std::vector<std::string> &kinds) {
  const std::string dir = ut::tmpDir() + "/lookup-keychain";
  REQUIRE(ut::makeDirs(dir));

  for (const std::string &kind : kinds) {
    std::string content;
    REQUIRE(ut::readFile(pki + "/" + kind + "-identity.pem", content));
    REQUIRE(ut::writeFile(dir + "/" + kind + ".pem", content));
  }

  return dir;
}

std::string contentOf(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

// Writes the files of ut::tmpDir() with these names into one PEM file.
std::string join(const std::string &file,
                 const std::vector<std::string> &names) {
  std::string content;

  for (const std::string &name : names)
    content += contentOf(ut::tmpDir() + "/" + name);

  REQUIRE(ut::writeFile(ut::tmpDir() + "/" + file, content));
  return ut::tmpDir() + "/" + file;
}

// The error of a lookup that must fail; empty if it does not.
std::string findError(const std::string &name,
                      const std::vector<std::string> &keychains = {}) {
  x509::Identity found;
  std::string error;
  return identity::findIdentity(name, keychains, identity::LookupPolicy(),
                                found, error)
             ? std::string()
             : error;
}

// The options of openssl for a validity, after the check that it has them.
std::vector<std::string> validFrom(const std::string &begin,
                                   const std::string &end) {
  const ut::RunResult probe = ut::runProcess(
      {harness::requireOpenSSL(), "x509", "-help"}, {"PATH=/usr/bin:/bin"});

  if (probe.err.find("-not_after") == std::string::npos)
    SKIP("openssl x509 has no -not_before and -not_after (OpenSSL 3.4)");

  return {"-not_before", begin + "0101000000Z", "-not_after",
          end + "0101000000Z"};
}

const char *const CA = "basicConstraints=critical,CA:TRUE\n";
const char *const Leaf = "keyUsage=critical,digitalSignature\n";

// Certificates with the key identifiers, as Apple's have them.
const char *const KeyedRoot = "basicConstraints=critical,CA:TRUE\n"
                              "subjectKeyIdentifier=hash\n";
const char *const KeyedCA = "basicConstraints=critical,CA:TRUE\n"
                            "subjectKeyIdentifier=hash\n"
                            "authorityKeyIdentifier=keyid\n";
const char *const KeyedLeaf = "keyUsage=critical,digitalSignature\n"
                              "authorityKeyIdentifier=keyid\n";

util::Bytes certificateOf(const std::string &name) {
  x509::Certificate certificate;
  std::string error;
  const std::string pem = contentOf(ut::tmpDir() + "/" + name + ".der");
  const util::Bytes der = util::toBytes(pem);
  REQUIRE(x509::parseCertificate(der, certificate, error));
  return der;
}

// The common names of the chain that the lookup of 'file' gives with these
// built-in certificates, or its error.
std::string chainWith(const std::string &file,
                      const std::vector<std::string> &intermediates,
                      const std::vector<std::string> &roots) {
  identity::LookupPolicy policy;
  policy.builtinIntermediates.clear();
  policy.builtinRoots.clear();

  for (const std::string &name : intermediates)
    policy.builtinIntermediates.push_back(certificateOf(name));

  for (const std::string &name : roots)
    policy.builtinRoots.push_back(certificateOf(name));

  x509::Identity found;
  std::string error, chain;

  if (!identity::findIdentity(file, {}, policy, found, error))
    return error;

  for (const x509::Certificate &certificate : found.chain)
    chain += (chain.empty() ? "" : ", ") + certificate.commonName;

  return chain;
}

} // unnamed namespace

TEST("without eligibility a common name of two kinds is ambiguous") {
  const std::string pki = harness::makeApplePKI();
  const std::string dir =
      makeKeychain(pki, {"developer-id", "developer-id-installer"});
  x509::Identity found;
  std::string error;
  CHECK(!identity::findIdentity("Developer ID", {dir},
                                identity::LookupPolicy(), found, error));
  CHECK(error.find("ambiguous") != std::string::npos);
}

TEST("eligibility is applied before the match is decided") {
  const std::string pki = harness::makeApplePKI();
  const std::string dir =
      makeKeychain(pki, {"developer-id", "developer-id-installer"});
  x509::Identity found;
  std::string error;
  REQUIRE(identity::findIdentity("Developer ID", {dir}, installerPolicy(),
                                 found, error));
  CHECK_EQ(found.chain.front().commonName,
           "Developer ID Installer: Test Org (TEAM123456)");
  CHECK(!identity::findIdentity("Application", {dir}, installerPolicy(), found,
                                error));
  CHECK_EQ(error, "Application: no identity found");
}

TEST("a file with one identity of another kind is refused") {
  const std::string pki = harness::makeApplePKI();
  x509::Identity found;
  std::string error;
  CHECK(identity::findIdentity(pki + "/developer-id-identity.pem", {},
                               identity::LookupPolicy(), found, error));
  CHECK(!identity::findIdentity(pki + "/developer-id-identity.pem", {},
                                installerPolicy(), found, error));
  CHECK(error.find("the identity is not an installer identity") !=
        std::string::npos);
  CHECK(identity::findIdentity(pki + "/mac-installer-identity.pem", {},
                               installerPolicy(), found, error));
}

TEST("an empty name selects nothing") {
  const std::string pki = harness::makeApplePKI();
  const std::string dir = makeKeychain(pki, {"developer-id"});
  CHECK_EQ(findError("D", {dir}), "");
  CHECK_EQ(findError("", {dir}), ": no identity found");
}

TEST("an exact name wins over partial matches") {
  // The common names are "Test <name>".
  harness::makeCertificate("Name", "", Leaf);
  harness::makeCertificate("Name 2", "", Leaf);
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));

  const auto add = [&](const std::string &file, const std::string &key) {
    const std::string content =
        contentOf(join(file, {key + ".key", key + ".pem"}));
    REQUIRE(ut::writeFile(dir + "/" + file, content));
  };
  const auto find = [&](const std::string &name) {
    x509::Identity found;
    std::string error;
    return identity::findIdentity(name, {dir}, identity::LookupPolicy(),
                                  found, error)
               ? found.chain.front().commonName
               : error;
  };

  add("first.pem", "Name");
  add("second.pem", "Name 2");
  CHECK_EQ(find("Test Name"), "Test Name");
  CHECK_EQ(find("test name"), "Test Name");
  CHECK_EQ(find("Test Name 2"), "Test Name 2");
  CHECK_CONTAINS(find("Test N"), "ambiguous");

  // Only now: a file system may ignore the case of "name" and "Name".
  harness::makeCertificate("name", "", Leaf);
  add("third.pem", "name");
  CHECK_EQ(find("Test Name"), "Test Name");
  CHECK_EQ(find("Test name"), "Test name");
  CHECK_CONTAINS(find("TEST NAME"), "ambiguous");
}

TEST("an encrypted key that is not needed does not matter") {
  harness::requireOpenSSL3();
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));

  for (const char *name : {"open", "pkcs8", "old", "other"})
    harness::makeCertificate(name, "", Leaf);

  const std::string open =
      contentOf(join("open-all.pem", {"open.key", "open.pem"}));
  REQUIRE(ut::writeFile(dir + "/open.pem", open));
  harness::runOpenSSL({"pkcs8", "-topk8", "-in", "pkcs8.key", "-out",
                       "pkcs8.enc", "-passout", "pass:first"});
  harness::runOpenSSL({"pkey", "-traditional", "-aes-256-cbc", "-in",
                       "old.key", "-out", "old.enc", "-passout",
                       "pass:second"});
  harness::runOpenSSL({"pkcs8", "-topk8", "-scrypt", "-in", "other.key",
                       "-out", "other.enc", "-passout", "pass:third"});

  for (const char *name : {"pkcs8", "old", "other"}) {
    const std::string content = contentOf(
        join("all.pem", {std::string(name) + ".enc",
                         std::string(name) + ".pem"}));
    REQUIRE(ut::writeFile(dir + "/" + name + ".pem", content));
  }

  identity::LookupPolicy policy;
  policy.passwordVariable = "OSXCROSS_TEST_LOOKUP_PASSWORD";
  policy.passwordFileVariable = "OSXCROSS_TEST_LOOKUP_PASSWORD_FILE";
  const auto find = [&](const std::string &name) {
    x509::Identity found;
    std::string error;
    return identity::findIdentity(name, {dir}, policy, found, error)
               ? found.chain.front().commonName
               : error;
  };

  // No password and no terminal.
  CHECK_EQ(find("Test open"), "Test open");
  // Only the key that shows the name is asked for.
  CHECK_CONTAINS(find("Test other"), "other.pem: the private key");
  CHECK_CONTAINS(find("Test pkcs8"), "pkcs8.pem: the private key has a "
                                     "password");

  // Each key opens with its own password, the others stay closed.
  setenv("OSXCROSS_TEST_LOOKUP_PASSWORD", "first", 1);
  CHECK_EQ(find("Test pkcs8"), "Test pkcs8");
  CHECK_CONTAINS(find("Test old"), "old.pem: cannot decrypt the private key");
  setenv("OSXCROSS_TEST_LOOKUP_PASSWORD", "second", 1);
  CHECK_EQ(find("Test old"), "Test old");
  // An algorithm that is not supported matters only for its own identity.
  CHECK_CONTAINS(find("Test other"), "other.pem: the encryption scheme");
  unsetenv("OSXCROSS_TEST_LOOKUP_PASSWORD");
}

TEST("a key of a type that cannot sign is skipped") {
  harness::requireOpenSSL3();
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  harness::makeCertificate("good", "", Leaf);
  const std::string good =
      contentOf(join("good-all.pem", {"good.key", "good.pem"}));
  REQUIRE(ut::writeFile(dir + "/good.pem", good));

  harness::runOpenSSL({"genpkey", "-genparam", "-algorithm", "DSA",
                       "-pkeyopt", "pbits:2048", "-out", "dsa.param"});
  const std::vector<std::vector<std::string>> types = {
      {"ed25519", "-algorithm", "ED25519"},
      {"ed448", "-algorithm", "ED448"},
      {"x25519", "-algorithm", "X25519"},
      {"dsa", "-paramfile", "dsa.param"},
      {"p521", "-algorithm", "EC", "-pkeyopt",
       "ec_paramgen_curve:P-521"}};

  for (const std::vector<std::string> &type : types) {
    std::vector<std::string> args = {"genpkey"};
    args.insert(args.end(), type.begin() + 1, type.end());
    args.insert(args.end(), {"-out", type[0] + ".key"});
    harness::runOpenSSL(args);
    const std::string content = contentOf(ut::tmpDir() + "/" + type[0] +
                                          ".key");
    REQUIRE(ut::writeFile(dir + "/" + type[0] + ".pem", content));
    CHECK_EQ(findError("Test good", {dir}), "");
    CHECK_EQ(findError("Test missing", {dir}),
             "Test missing: no identity found");
    CHECK_CONTAINS(findError(dir + "/" + type[0] + ".pem"),
                   type[0] + ".pem: unsupported private key");
  }

  // SEC 1, without PKCS#8.
  harness::runOpenSSL({"ecparam", "-name", "secp521r1", "-genkey", "-noout",
                       "-out", "sec1.key"});
  REQUIRE(ut::writeFile(dir + "/sec1.pem",
                        contentOf(ut::tmpDir() + "/sec1.key")));
  CHECK_EQ(findError("Test good", {dir}), "");

  // The asked for identity is the one of an unsupported key, in one file
  // or in two, in PEM and in PKCS#12.
  for (const char *name : {"ed25519", "p521"}) {
    harness::runOpenSSL({"req", "-x509", "-key", std::string(name) + ".key",
                         "-subj", std::string("/CN=Test ") + name, "-days",
                         "30", "-out", std::string(name) + ".crt"});
    const std::string certificate =
        contentOf(ut::tmpDir() + "/" + name + ".crt");
    REQUIRE(ut::writeFile(dir + "/" + name + "-cert.pem", certificate));
    CHECK_CONTAINS(findError(std::string("Test ") + name, {dir}),
                   "unsupported private key");
    REQUIRE(std::remove((dir + "/" + name + "-cert.pem").c_str()) == 0);
  }

  harness::runOpenSSL({"pkcs12", "-export", "-inkey", "ed25519.key", "-in",
                       "ed25519.crt", "-out", "ed25519.p12", "-passout",
                       "pass:"});
  REQUIRE(ut::writeFile(dir + "/ed25519.p12",
                        contentOf(ut::tmpDir() + "/ed25519.p12")));
  CHECK_EQ(findError("Test good", {dir}), "");
  CHECK_CONTAINS(findError("Test ed25519", {dir}),
                 "ed25519.p12: unsupported private key");
  CHECK_CONTAINS(findError(dir + "/ed25519.p12"), "unsupported private key");

  // A damaged key is still an error.
  harness::makeCertificate("damaged", "", Leaf);
  std::string key = contentOf(ut::tmpDir() + "/damaged.key");
  key.replace(key.find('\n') + 1, 8, "AAAAAAAA");
  REQUIRE(ut::writeFile(dir + "/damaged.pem", key));
  CHECK_CONTAINS(findError("Test good", {dir}), "damaged.pem: ");
}

TEST("a chain without one of the issuers is refused") {
  harness::makeCertificate("root", "", CA);
  harness::makeCertificate("ca", "root", CA);
  harness::makeCertificate("leaf", "ca", Leaf);
  harness::makeCertificate("alone", "", Leaf);
  const std::string advice =
      " is missing; put it into the file or the keychain directory";
  const std::string noCA =
      "the certificate of the issuer \"Test ca\" of \"Test leaf\"" + advice;

  const std::string leafOnly = join("only.pem", {"leaf.key", "leaf.pem"});
  CHECK_EQ(findError(leafOnly), leafOnly + ": " + noCA);
  CHECK_EQ(findError("Test leaf", {leafOnly}), "Test leaf: " + noCA);

  const std::string p12 = ut::tmpDir() + "/only.p12";
  harness::runOpenSSL({"pkcs12", "-export", "-inkey", "leaf.key", "-in",
                       "leaf.pem", "-out", p12, "-passout", "pass:"});
  CHECK_EQ(findError(p12), p12 + ": " + noCA);

  const std::string withRoot =
      join("with-root.pem", {"leaf.key", "leaf.pem", "root.pem"});
  CHECK_EQ(findError(withRoot), withRoot + ": " + noCA);

  const std::string noRoot =
      join("no-root.pem", {"leaf.key", "leaf.pem", "ca.pem"});
  CHECK_EQ(findError(noRoot), noRoot + ": the certificate of the issuer "
                                       "\"Test root\" of \"Test ca\"" +
                                  advice);

  CHECK_EQ(findError(join("all.pem", {"root.pem", "leaf.pem", "leaf.key",
                                      "ca.pem"})),
           "");
  CHECK_EQ(findError("Test leaf", {leafOnly, noRoot, withRoot}), "");
  // A self-signed certificate is its own root.
  CHECK_EQ(findError(join("self.pem", {"alone.key", "alone.pem"})), "");
}

TEST("the built-in certificates complete a chain") {
  harness::makeCertificate("root", "", KeyedRoot);
  harness::makeCertificate("ca", "root", KeyedCA);
  harness::makeCertificate("leaf", "ca", KeyedLeaf);
  const std::string only = join("only.pem", {"leaf.key", "leaf.pem"});
  const std::string full = "Test leaf, Test ca, Test root";

  CHECK_EQ(chainWith(only, {"ca"}, {"root"}), full);
  CHECK_EQ(chainWith(join("ca-too.pem", {"leaf.key", "leaf.pem", "ca.pem"}),
                     {}, {"root"}),
           full);
  CHECK_EQ(chainWith(join("root-too.pem",
                          {"leaf.key", "leaf.pem", "root.pem"}),
                     {"ca"}, {}),
           full);
  CHECK_CONTAINS(chainWith(only, {"ca"}, {}),
                 "the certificate of the issuer \"Test ca\" of \"Test "
                 "leaf\" is missing");
}

TEST("a built-in certificate never replaces one of the files") {
  harness::makeCertificate("root", "", KeyedRoot);
  harness::makeCertificate("ca", "root", KeyedCA);
  harness::makeCertificate("leaf", "ca", KeyedLeaf);
  join("first.pem", {"ca.pem"});
  const std::string der = contentOf(ut::tmpDir() + "/ca.der");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/first.der", der));
  // The same name with another key: it did not sign the leaf.
  harness::makeCertificate("ca", "root", KeyedCA);

  const std::string wrong =
      join("wrong.pem", {"leaf.key", "leaf.pem", "ca.pem"});
  CHECK_CONTAINS(chainWith(wrong, {"first"}, {"root"}), "is missing");

  // As a built-in one it is not taken either, by its key identifier.
  const std::string only = join("only.pem", {"leaf.key", "leaf.pem"});
  CHECK_CONTAINS(chainWith(only, {"ca"}, {"root"}), "is missing");
  CHECK_EQ(chainWith(only, {"ca", "first"}, {"root"}),
           "Test leaf, Test ca, Test root");
}

TEST("Apple's built-in intermediates are issued by the built-in roots") {
  const identity::LookupPolicy policy;
  CHECK_EQ(policy.builtinIntermediates.size(), 7u);
  CHECK_EQ(policy.builtinRoots.size(), 2u);
  std::string error;

  for (const util::Bytes &der : policy.builtinIntermediates) {
    x509::Certificate intermediate;
    REQUIRE(x509::parseCertificate(der, intermediate, error));
    CHECK(intermediate.isCA);
    int issuers = 0;

    for (const util::Bytes &rootDER : policy.builtinRoots) {
      x509::Certificate root;
      REQUIRE(x509::parseCertificate(rootDER, root, error));

      if (root.subjectName == intermediate.issuer &&
          root.subjectKeyIdentifier == intermediate.authorityKeyIdentifier &&
          x509::isSignedBy(intermediate, root, error))
        ++issuers;
    }

    CHECK_EQ(issuers, 1);
  }
}

TEST("an issuer that is only in a file with a password") {
  harness::makeCertificate("root", "", CA);
  harness::makeCertificate("ca", "root", CA);
  harness::makeCertificate("leaf", "ca", Leaf);
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  std::string content;
  REQUIRE(ut::readFile(join("only.pem", {"leaf.key", "leaf.pem"}), content));
  REQUIRE(ut::writeFile(dir + "/leaf.pem", content));
  join("issuers.pem", {"ca.pem", "root.pem"});
  harness::runOpenSSL({"pkcs12", "-export", "-nokeys", "-in", "issuers.pem",
                       "-out", "keychain/issuers.p12", "-passout",
                       "pass:secret"});

  CHECK_EQ(findError("Test leaf", {dir}),
           "Test leaf: the certificate of the issuer \"Test ca\" of \"Test "
           "leaf\" is missing; put it into the file or the keychain directory "
           "(not opened, because another file has the identity, and with a "
           "password: " + dir + "/issuers.p12)");
}

TEST("two issuers with the same name") {
  harness::makeCertificate("root", "", CA);
  harness::makeCertificate("ca", "root", CA);
  harness::makeCertificate("leaf", "ca", Leaf);
  const std::string issuer = join("ca1.pem", {"ca.pem"});
  harness::makeCertificate("ca", "root", CA);
  const std::string identity =
      contentOf(join("id.pem", {"leaf.key", "leaf.pem", "root.pem"}));
  const std::string right = contentOf(issuer), wrong =
      contentOf(ut::tmpDir() + "/ca.pem");
  const std::string file = ut::tmpDir() + "/keys.pem";

  for (const std::string &cas : {right + wrong, wrong + right}) {
    REQUIRE(ut::writeFile(file, identity + cas));
    x509::Identity found;
    std::string error;
    REQUIRE(identity::findIdentity(file, {}, identity::LookupPolicy(), found,
                                   error));
    REQUIRE(found.chain.size() == 3);
    CHECK(x509::isSignedBy(found.chain[0], found.chain[1], error));
  }

  REQUIRE(ut::writeFile(file, identity + wrong));
  CHECK_CONTAINS(findError(file),
                 "\"Test leaf\" is not signed by \"Test ca\"");
}

TEST("a file with an expired certificate or one that is not valid yet") {
  harness::makeCertificate("root", "", CA);
  harness::makeCertificate("old", "root", Leaf, "1",
                           validFrom("2015", "2016"));
  harness::makeCertificate("new", "root", Leaf, "1",
                           validFrom("2098", "2099"));
  const std::string old = join("a.pem", {"old.key", "old.pem", "root.pem"});
  const std::string next = join("b.pem", {"new.key", "new.pem", "root.pem"});
  CHECK_EQ(findError(old),
           old + ": the certificate \"Test old\" has expired");
  CHECK_EQ(findError(next),
           next + ": the certificate \"Test new\" is not valid yet");
}

// Measured with Apple's codesign on macOS 26, which also signs with an issuer
// that has expired.
TEST("an issuer that is valid comes before one that has expired") {
  harness::makeCertificate("root", "", CA);
  harness::makeCertificate("ca", "root", CA);
  harness::makeCertificate("leaf", "ca", Leaf);
  const std::string d = ut::tmpDir() + "/";
  // The same key and name.
  std::vector<std::string> command = {
      "x509", "-req", "-in", d + "ca.csr", "-CA", d + "root.pem", "-CAkey",
      d + "root.key", "-set_serial", "8", "-extfile", d + "ca.ext", "-out",
      d + "expired.pem"};
  const std::vector<std::string> period = validFrom("2015", "2016");
  command.insert(command.end(), period.begin(), period.end());
  harness::runOpenSSL(command);

  for (const std::vector<std::string> &cas :
       {std::vector<std::string>{"ca.pem", "expired.pem"},
        std::vector<std::string>{"expired.pem", "ca.pem"},
        std::vector<std::string>{"expired.pem"}}) {
    std::vector<std::string> names = {"leaf.key", "leaf.pem", "root.pem"};
    names.insert(names.end(), cas.begin(), cas.end());
    x509::Identity found;
    std::string error;
    REQUIRE(identity::findIdentity(join("keys.pem", names), {},
                                   identity::LookupPolicy(), found, error));
    REQUIRE(found.chain.size() == 3);
    CHECK_EQ(found.chain[1].notAfter == 1451606400, cas.size() == 1);
  }
}

#ifndef _WIN32
TEST("a PKCS#12 password comes from the variable of the policy") {
  const std::string pki = harness::makeApplePKI();
  const std::string dir = ut::tmpDir() + "/lookup-p12";
  std::string content;
  REQUIRE(ut::makeDirs(dir));
  REQUIRE(ut::readFile(pki + "/mac-installer.p12", content));
  REQUIRE(ut::writeFile(dir + "/a.p12", content));
  x509::Identity found;
  std::string error;

  setenv("OSXCROSS_TEST_LOOKUP_PASSWORD", "wrong", 1);
  CHECK(!identity::findIdentity("Mac Developer Installer", {dir},
                                installerPolicy(), found, error));
  setenv("OSXCROSS_TEST_LOOKUP_PASSWORD", "test", 1);
  CHECK(identity::findIdentity("Mac Developer Installer", {dir},
                               installerPolicy(), found, error));
  setenv("OSXCROSS_TEST_LOOKUP_PASSWORD_FILE", "/nonexistent", 1);
  CHECK(!identity::findIdentity("Mac Developer Installer", {dir},
                                installerPolicy(), found, error));
  CHECK_EQ(error,
           "set only one of OSXCROSS_TEST_LOOKUP_PASSWORD and "
           "OSXCROSS_TEST_LOOKUP_PASSWORD_FILE");
  unsetenv("OSXCROSS_TEST_LOOKUP_PASSWORD");
  unsetenv("OSXCROSS_TEST_LOOKUP_PASSWORD_FILE");
}
#endif
