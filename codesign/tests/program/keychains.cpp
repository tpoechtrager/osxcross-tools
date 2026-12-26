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

#include <sys/stat.h>
#include <unistd.h>

#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "harness/program.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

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

std::string contentOf(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

// Runs codesign in a pseudo terminal with python's pty module and types
// each of 'answers' after a prompt. Returns what the terminal showed and
// the exit code in the last line.
std::string runInTerminal(const std::vector<std::string> &args,
                          const std::vector<std::string> &answers) {
  static const char *const Script = R"(
import os, pty, sys
answers = sys.argv[1].split('|') if sys.argv[1] else []
pid, fd = pty.fork()
if pid == 0:
    # Without it, the sanitizer runtime of macOS warns at every start.
    os.environ['MallocNanoZone'] = '0'
    os.execv(sys.argv[2], sys.argv[2:])
shown = b''
while True:
    try:
        data = os.read(fd, 4096)
    except OSError:
        break
    if not data:
        break
    shown += data
    if shown.endswith(b': ') and answers:
        os.write(fd, answers.pop(0).encode() + b'\n')
_, status = os.waitpid(pid, 0)
sys.stdout.write(shown.decode().replace('\r\n', '\n'))
print(os.WEXITSTATUS(status) if os.WIFEXITED(status) else -1)
)";
  std::string joined;

  for (const std::string &answer : answers)
    joined += (joined.empty() ? "" : "|") + answer;

  // Offline, as in harness::runCodesign().
  std::vector<std::string> command = {
      joined, ut::executableDir() + "/codesign", "--timestamp=none"};
  command.insert(command.end(), args.begin(), args.end());
  return harness::runPython(Script, command).out;
}

} // unnamed namespace

TEST("a keychain file and a keychain directory") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string p12 = ut::tmpDir() + "/open.p12";
  harness::writePKCS12(pki, pki.leafKey, pki.leafPEM, p12, "");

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
  harness::writePKCS12(pki, pki.leafKey, pki.leafPEM,
                       ut::tmpDir() + "/.config/osxcross/keychains/a.p12", "");
  ut::RunResult result = harness::runCodesign({"-s", "Developer ID", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");

  REQUIRE(ut::makeDirs(ut::tmpDir() + "/xdg/osxcross/keychains"));
  result = harness::runCodesign(
      {"-f", "-s", "Developer ID", path},
      {"XDG_CONFIG_HOME=" + ut::tmpDir() + "/xdg"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "Developer ID: no identity found\n");

  harness::writePKCS12(pki, pki.leafKey, pki.leafPEM,
                       ut::tmpDir() + "/xdg/osxcross/keychains/b.p12", "");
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
  const std::string other = harness::makeLeaf(pki, "other", {"-days", "30"});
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

// Measured with codesign on macOS 26.
TEST("certificates that are not for code signing") {
  const std::string pki = harness::makeApplePKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string installer = pki + "/developer-id-installer-identity.pem";
  ut::RunResult result = harness::runCodesign({"-s", installer, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err,
           installer + ": the certificate is not for code signing\n");
  result = harness::runCodesign(
      {"-s", "Developer ID", "--keychain", installer, path});
  CHECK_EQ(result.err, "Developer ID: no identity found\n");

  // The usual two identities next to each other.
  result = harness::runCodesign(
      {"-s", "Developer ID", "--keychain", installer, "--keychain",
       pki + "/developer-id-identity.pem", path});
  CHECK_EQ(result.exitCode, 0);

  const std::string purpose = "extendedKeyUsage=codeSigning\n";
  const std::string signing = "keyUsage=digitalSignature\n";

  for (const auto &row : std::vector<std::pair<std::string, bool>>{
           {signing + purpose, true},
           {signing + "extendedKeyUsage=serverAuth,codeSigning\n", true},
           {signing, false},
           {signing + "extendedKeyUsage=anyExtendedKeyUsage\n", false},
           {signing + "extendedKeyUsage=serverAuth\n", false},
           {purpose, false},
           {purpose + "keyUsage=nonRepudiation\n", false},
           {purpose + "keyUsage=keyEncipherment\n", false}}) {
    ut::Context context(row.first);
    harness::makeCertificate("own", "", row.first);
    const std::string file = ut::tmpDir() + "/own-identity.pem";
    REQUIRE(ut::writeFile(file, contentOf(ut::tmpDir() + "/own.key") +
                                    contentOf(ut::tmpDir() + "/own.pem")));
    CHECK_EQ(harness::runCodesign({"-fs", file, path}).exitCode,
             row.second ? 0 : 1);
    result = harness::runCodesign(
        {"-fs", "Test own", "--keychain", file, path});
    CHECK_EQ(result.exitCode, row.second ? 0 : 1);
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
  }
}

TEST("a chain without one of the issuers") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string before = contentOf(path);
  const std::string file = ut::tmpDir() + "/leaf.pem";
  REQUIRE(ut::writeFile(file, contentOf(pki.leafKey) +
                                  contentOf(pki.leafPEM)));
  const ut::RunResult result = harness::runCodesign({"-s", file, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err,
           file + ": the certificate of the issuer \"Test Developer ID CA\" of "
                  "\"Developer ID Application: Test (TEAM123456)\" is "
                  "missing; put it into the file or the keychain directory\n");
  CHECK(contentOf(path) == before);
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
    const std::string leaf = harness::makeLeaf(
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

TEST("a PKCS#12 password from the environment or a file") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");

  ut::RunResult result = harness::runCodesign(
      {"-s", "Developer ID", "--timestamp=none", "--keychain",
       pki.identityP12, path},
      {"OSXCROSS_CODESIGN_PASSWORD=secret"});
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);

  const std::string file = ut::tmpDir() + "/password";
  const std::string env = "OSXCROSS_CODESIGN_PASSWORD_FILE=" + file;
  const std::vector<std::string> args = {"-fs", pki.identityP12,
                                         "--timestamp=none", path};
  result = harness::runCodesign(args, {env});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "cannot read OSXCROSS_CODESIGN_PASSWORD_FILE");

  for (const char *text : {"secret", "secret\n", "secret\r\n"}) {
    REQUIRE(ut::writeFile(file, text));
    CHECK_EQ(harness::runCodesign(args, {env}).err,
             path + ": replacing existing signature\n");
  }

  result = harness::runCodesign(args, {env, "OSXCROSS_CODESIGN_PASSWORD=x"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "set only one");

  REQUIRE(ut::writeFile(file, "secret \n"));
  result = harness::runCodesign(args, {env});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "wrong password");
  CHECK(result.err.find("secret") == std::string::npos);
}

TEST("a PKCS#12 file without a password source or terminal") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  auto result = harness::runCodesign({"-s", pki.identityP12, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, ": the PKCS#12 file has a password");

  // Files with a password are opened only if the others have no match.
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  std::string p12;
  REQUIRE(ut::readFile(pki.identityP12, p12));
  REQUIRE(ut::writeFile(dir + "/locked.p12", p12));
  harness::writePKCS12(pki, pki.leafKey, pki.leafPEM, dir + "/open.p12",
                       "");
  result = harness::runCodesign(
      {"-s", "Developer ID", "--keychain", dir, path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
}

TEST("an encrypted PEM key that is not needed does not matter") {
  harness::requireOpenSSL3();
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  std::string content;
  REQUIRE(ut::readFile(pki.identityPEM, content));
  REQUIRE(ut::writeFile(dir + "/identity.pem", content));
  // The key of another identity.
  harness::runOpenSSL({"genpkey", "-algorithm", "RSA", "-aes-256-cbc",
                       "-pass", "pass:other", "-out",
                       "keychain/other.pem"});

  auto result = harness::runCodesign(
      {"-s", "Developer ID", "--keychain", dir, path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");

  // Its password is not asked for, and a wrong one does not matter.
  result = harness::runCodesign(
      {"-f", "-s", "Developer ID", "--keychain", dir, path},
      {"OSXCROSS_CODESIGN_PASSWORD=wrong"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": replacing existing signature\n");
}

TEST("the password of a PKCS#12 file at a terminal") {
  harness::requirePython();
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string prompt = "Password for " + pki.identityP12 + ": ";

  // The password is not echoed.
  CHECK_EQ(runInTerminal({"-s", "Developer ID", "--keychain",
                          pki.identityP12, path},
                         {"secret"}),
           prompt + "\n0\n");
  CHECK_EQ(runInTerminal({"-f", "-s", pki.identityP12, path},
                         {"wrong", "secret"}),
           prompt + "\n" + prompt + "\n" + path +
               ": replacing existing signature\n0\n");
  CHECK_EQ(runInTerminal({"-f", "-s", pki.identityP12, path},
                         {"a", "b", "c"}),
           prompt + "\n" + prompt + "\n" + prompt + "\n" + pki.identityP12 +
               ": the MAC of the PKCS#12 file does not match (wrong "
               "password?)\n1\n");
}

TEST("a file given to -s must hold exactly one identity") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string other = harness::makeLeaf(pki, "second", {"-days", "30"});
  const std::string two = ut::tmpDir() + "/two.pem";
  REQUIRE(ut::writeFile(two, contentOf(pki.identityPEM) +
                                 contentOf(other + ".key") +
                                 contentOf(other + ".pem")));

  ut::RunResult result = harness::runCodesign({"-s", two, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, two + ": the file has 2 identities instead of one\n");

  result = harness::runCodesign({"-s", pki.rootPEM, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err,
           pki.rootPEM + ": the file has 0 identities instead of one\n");

  // The file is used as it is: neither --keychain nor the name rules
  // apply.
  result = harness::runCodesign(
      {"-s", pki.identityPEM, "--keychain", pki.rootPEM, path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
}

TEST("a keychain with a file that cannot be read or is not valid") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  REQUIRE(ut::writeFile(dir + "/a.pem", contentOf(pki.identityPEM)));
  REQUIRE(ut::writeFile(dir + "/b.pem",
                        "-----BEGIN CERTIFICATE-----\nAAAA\n"
                        "-----END CERTIFICATE-----\n"));
  ut::RunResult result = harness::runCodesign(
      {"-s", "Developer ID", "--keychain", dir, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, dir + "/b.pem: invalid certificate\n");

  // A file that is neither PEM nor a certificate is tried as PKCS#12.
  REQUIRE(ut::writeFile(dir + "/b.pem", ""));
  result = harness::runCodesign(
      {"-s", "Developer ID", "--keychain", dir, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, dir + "/b.pem: not a PKCS#12 file\n");
}

TEST("the first of equal identities wins") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string other = harness::makeLeaf(pki, "second", {"-days", "30"});
  const std::string first = ut::tmpDir() + "/first";
  const std::string second = ut::tmpDir() + "/second";
  REQUIRE(ut::makeDirs(first));
  REQUIRE(ut::makeDirs(second));
  REQUIRE(ut::writeFile(first + "/x.pem", contentOf(pki.identityPEM)));
  REQUIRE(ut::writeFile(second + "/x.pem", contentOf(pki.identityPEM)));
  REQUIRE(ut::writeFile(second + "/y.pem", contentOf(other + ".key") +
                                               contentOf(other + ".pem") +
                                               contentOf(pki.dir +
                                                         "/chain.pem")));
  const std::string message =
      ": ambiguous (matches \"Developer ID Application: Test (TEAM123456)\" "
      "and \"Developer ID Application: Test (TEAM123456)\" in ";

  // The identity of x.pem is in both keychains; the keychain that is named
  // first has it, so the reported keychain is 'first'.
  ut::RunResult result = harness::runCodesign(
      {"-s", "Developer", "--keychain", first, "--keychain", second, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "Developer" + message + first + ")\n");

  result = harness::runCodesign(
      {"-s", "Developer", "--keychain", second, "--keychain", first, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "Developer" + message + second + ")\n");
}

TEST("PKCS#12 files of a keychain are opened one by one") {
  harness::requirePython();
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string other = harness::makeLeaf(
      pki, "second", {"-days", "30"}, "Developer ID Application: Other");
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  REQUIRE(ut::writeFile(dir + "/a.p12", contentOf(pki.identityP12)));
  harness::writePKCS12(pki, other + ".key", other + ".pem", dir + "/b.p12",
                       "other");

  // The files are asked in the order of their names, each with its own
  // prompt and three tries.
  const std::string promptA = "Password for " + dir + "/a.p12: ";
  const std::string promptB = "Password for " + dir + "/b.p12: ";
  CHECK_EQ(runInTerminal({"-s", "Developer ID Application: Other",
                          "--keychain", dir, path},
                         {"secret", "bad", "other"}),
           promptA + "\n" + promptB + "\n" + promptB + "\n0\n");
  CHECK_EQ(runInTerminal({"-f", "-s", "Developer ID", "--keychain", dir, path},
                         {"secret", "other"}),
           promptA + "\n" + promptB + "\nDeveloper ID: ambiguous (matches "
               "\"Developer ID Application: Test (TEAM123456)\" and "
               "\"Developer ID Application: Other\" in " + dir + ")\n1\n");

  // One password from the environment: a file that it does not open is left
  // out, and is the error if no other one has the identity.
  ut::RunResult result = harness::runCodesign(
      {"-f", "-s", "Developer ID", "--keychain", dir, path},
      {"OSXCROSS_CODESIGN_PASSWORD=secret"});
  CHECK_EQ(result.exitCode, 0);
  result = harness::runCodesign(
      {"-f", "-s", "Developer ID Application: Other", "--keychain", dir, path},
      {"OSXCROSS_CODESIGN_PASSWORD=secret"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, dir + "/b.p12: the MAC of the PKCS#12 file does not "
                       "match (wrong password?)\n");
}

TEST("a keychain file that cannot be read") {
  if (geteuid() == 0)
    SKIP("root reads every file");

  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  const std::string file = dir + "/locked.pem";
  REQUIRE(ut::writeFile(file, contentOf(pki.identityPEM)));
  REQUIRE(chmod(file.c_str(), 0) == 0);
  const ut::RunResult result = harness::runCodesign(
      {"-s", "Developer ID", "--keychain", dir, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, file + ": cannot read the file\n");
}

TEST("identities that appear after unlocking come after the open files") {
  // The key of "Late" is in an open file, its certificate in a PKCS#12
  // file with a password, which also holds the key and certificate of
  // "Early". The identity of "Late" needs the unlocked file.
  harness::requirePython();
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string early = harness::makeLeaf(pki, "early", {"-days", "30"},
                                            "Developer ID Application: Early");
  const std::string late = harness::makeLeaf(pki, "late", {"-days", "30"},
                                          "Developer ID Application: Late");
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  harness::writePKCS12(pki, early + ".key", early + ".pem", dir + "/a.p12",
                       "secret");
  REQUIRE(ut::writeFile(dir + "/b.pem", contentOf(late + ".key")));
  harness::runOpenSSL({"pkcs12", "-export", "-nokeys", "-in", late + ".pem",
                       "-certfile", pki.dir + "/chain.pem", "-out",
                       dir + "/c.p12", "-passout", "pass:secret"});
  const ut::RunResult result = harness::runCodesign(
      {"-s", "Developer ID Application", "--keychain", dir, path},
      {"OSXCROSS_CODESIGN_PASSWORD=secret"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "Developer ID Application: ambiguous (matches "
                       "\"Developer ID Application: Late\" and "
                       "\"Developer ID Application: Early\" in " +
                           dir + ")\n");
}
