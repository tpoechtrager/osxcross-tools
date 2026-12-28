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
 *  exception for OpenSSL; see productsign/COPYING.                    *
 ***********************************************************************/

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cstdlib>
#include <ctime>

#include "common/crypto/x509/x509.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "common/formats/package/output.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/python.h"
#include "common/tests/harness/timestamps.h"
#include "common/tests/harness/web-server.h"
#include "common/tests/harness/xar-fixtures.h"
#include "common/tls/tls.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The messages are those of Apple's productsign on macOS 26.

namespace {

const char *const Usage =
    "Usage: productsign [options] --sign <identity> <input-product-path> "
    "<output-product-path>\n"
    "       productsign --version\n\n";

std::string read(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

// A directory with the identities of the PKI as a keychain, and an unsigned
// package.
struct Setup {
  Setup() {
    pki = harness::makeApplePKI();
    keychain = ut::tmpDir() + "/keychain";
    ut::removeAll(keychain);
    REQUIRE(ut::makeDirs(keychain));

    for (const char *kind : {"developer-id-installer", "mac-installer",
                             "developer-id"})
      REQUIRE(ut::writeFile(keychain + "/" + kind + ".pem",
                            read(pki + "/" + kind + "-identity.pem")));

    input = ut::tmpDir() + "/in.pkg";
    output = ut::tmpDir() + "/out.pkg";
    unlink(output.c_str());
    REQUIRE(ut::writeFile(input, harness::makeUnsignedPackage()));
  }

  std::vector<std::string> args(const std::string &identity,
                                std::vector<std::string> more =
                                    std::vector<std::string>()) const {
    std::vector<std::string> list = {"--keychain", keychain, "--sign",
                                     identity};
    list.insert(list.end(), more.begin(), more.end());
    list.push_back(input);
    list.push_back(output);
    return list;
  }

  std::string pki, keychain, input, output;
};

archive::XarSignatureStatus check(const std::string &path,
                                  const std::string &pki,
                                  archive::XarSignatureDetail &detail) {
  const std::string bytes = read(path);
  const util::Bytes data = util::toBytes(bytes);
  archive::MemorySource source(data);
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  x509::KeyFile contents;
  REQUIRE(x509::readKeyFile(util::toBytes(read(pki + "/root.pem")), "",
                            contents, error) == x509::PKCS12_OK);
  archive::XarTrust trust =
      archive::getInstallerTrust(0, {contents.certificates.front().der});
  trust.time = static_cast<int64_t>(time(nullptr));
  return archive::inspectXarSignature(reader, trust, detail, error);
}

} // unnamed namespace

TEST("a wrong command line shows the usage of Apple's productsign") {
  harness::Result result = harness::runTool({});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, Usage);
  CHECK_EQ(result.out, "");

  result = harness::runTool({"--sign", "X", "only-one"});
  CHECK_EQ(result.err, Usage);
  result = harness::runTool({"-s", "X", "a", "b"});
  CHECK_EQ(result.err, Usage);

  result = harness::runTool({"--bogus"});
  CHECK_EQ(result.err, "productsign: unrecognized option `--bogus'\n" +
                           std::string(Usage));
  result = harness::runTool({"--sign"});
  CHECK_EQ(result.err, "productsign: option `--sign' requires an argument\n" +
                           std::string(Usage));
  // "--sig" may also mean --signature-size, "--t" also --tool-version.
  for (const std::string option : {"--s", "--si", "--sig", "--t"}) {
    result = harness::runTool({option, "X", "a", "b"});
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.err, "productsign: option `" + option +
                             "' is ambiguous\n" + std::string(Usage));
  }

  result = harness::runTool({"--sig=X", "a", "b"});
  CHECK_EQ(result.err, "productsign: option `--sig' is ambiguous\n" +
                           std::string(Usage));
  result = harness::runTool({"--k"});
  CHECK_EQ(result.err,
           "productsign: option `--keychain' requires an argument\n" +
               std::string(Usage));
  result = harness::runTool({"--keychain"});
  CHECK_EQ(result.err,
           "productsign: option `--keychain' requires an argument\n" +
               std::string(Usage));

  result = harness::runTool({"a.pkg", "b.pkg"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "productsign: error: --sign is required to specify a "
                       "signing identity.\n");

  result = harness::runTool({"--sign", "X", "--timestamp=bogus", "a", "b"});
  CHECK_EQ(result.err,
           "productsign: error: unsupported --timestamp value \"bogus\".\n");
  result = harness::runTool(
      {"--sign", "X", "--timestamp=ftp://localhost:1/", "a", "b"});
  CHECK_EQ(result.err,
           "productsign: error: unsupported --timestamp value "
           "\"ftp://localhost:1/\".\n");
}

TEST("--version, which no abbreviation selects") {
  harness::Result result = harness::runTool({"--version"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "OSXCross productsign unknown commit (built unknown)\n");
  CHECK_EQ(result.err, "");
  result = harness::runTool({"--version=1"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "`--version' doesn't allow an argument");
  result = harness::runTool({"--vers"});
  CHECK_CONTAINS(result.err, "unrecognized option `--vers'");
}

TEST("the input, the output and the identity are checked as Apple's does") {
  Setup setup;
  harness::Result result =
      harness::runTool({"--sign", "X", "nonexist.pkg", setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "productsign: error: input product archive "
                       "\"nonexist.pkg\" not found.\n");

  result = harness::runTool({"--sign", "X", setup.input, setup.input});
  CHECK_EQ(result.err, "productsign: error: input and output product archive "
                       "paths cannot be the same.\n");

  const std::string dir = ut::tmpDir() + "/dir.pkg";
  REQUIRE(ut::makeDirs(dir));
  result = harness::runTool({"--sign", "X", dir, setup.output});
  CHECK_EQ(result.err, "productsign: error: \"" + dir +
                           "\" is not a package format which supports "
                           "signing.\n\n");

  // Before the identity is looked up.
  result = harness::runTool({"--sign", "X", setup.input, dir});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "productsign: error: The output path must be a file.\n");

  result = harness::runTool(setup.args("Nobody"));
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "productsign: error: Could not find appropriate signing identity "
           "for \xe2\x80\x9cNobody\xe2\x80\x9d in keychain at \xe2\x80\x9c" +
               setup.keychain + "\xe2\x80\x9d.\n");
  CHECK(!ut::pathExists(setup.output));

  // A code signing identity is not an installer identity.
  result = harness::runTool(setup.args("Developer ID Application"));
  CHECK_CONTAINS(result.err, "Could not find appropriate signing identity");
  CHECK(!ut::pathExists(setup.output));
}

TEST("an identity needs a name and all of its issuers") {
  const Setup setup;
  harness::Result result = harness::runTool(setup.args(""));
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err,
                 "Could not find appropriate signing identity for "
                 "\xe2\x80\x9c\xe2\x80\x9d in keychain at ");

  const std::string kind = setup.pki + "/developer-id-installer";
  const std::string path = ut::tmpDir() + "/leaf.pem";
  REQUIRE(ut::writeFile(path, read(kind + ".key") + read(kind + ".pem")));
  result = harness::runTool(
      {"--sign", path, "--timestamp=none", setup.input, setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "productsign: error: " + path +
               ": the certificate of the issuer \"Test Developer ID CA\" of "
               "\"Developer ID Installer: Test Org (TEAM123456)\" is missing; "
               "put it into the file or the keychain directory\n");
  CHECK(access(setup.output.c_str(), F_OK) != 0);
}

TEST("a package is signed with an installer identity") {
  Setup setup;
  const std::string before = read(setup.input);
  const harness::Result result = harness::runTool(
      setup.args("Developer ID Installer: Test Org (TEAM123456)",
                 {"--timestamp=none"}));
  CHECK_EQ(result.status, 0);
  // The test package has neither Distribution nor PackageInfo.
  CHECK_EQ(result.err,
           "productsign: warning: \"" + setup.input +
               "\" is a XAR archive but not a package: it has no "
               "Distribution or PackageInfo file\n"
           "productsign: signing product with identity \"Developer ID "
           "Installer: Test Org (TEAM123456)\" from keychain " +
               setup.keychain + "\n"
               "productsign: adding certificate \"Test Developer ID CA\"\n"
               "productsign: adding certificate \"Test Root CA\"\n"
               "productsign: Wrote signed product archive to " +
               setup.output + "\n");
  CHECK_EQ(read(setup.input), before);

  archive::XarSignatureDetail detail;
  CHECK(check(setup.output, setup.pki, detail) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(detail.policy, "Developer ID Installer");
  CHECK_EQ(detail.timestamp, 0);

  // A part of the name is enough; the other installer identity.
  const harness::Result mas = harness::runTool(
      setup.args("Mac Developer Installer", {"--timestamp=none"}));
  CHECK_EQ(mas.status, 0);
  CHECK(check(setup.output, setup.pki, detail) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(detail.policy, "3rd Party Mac Developer Installer");
}

TEST("an encrypted PEM key that is not needed does not matter") {
  harness::requireOpenSSL3();
  Setup setup;
  // The key of another identity.
  harness::runOpenSSL({"genpkey", "-algorithm", "RSA", "-aes-256-cbc",
                       "-pass", "pass:other", "-out",
                       "keychain/other.pem"});
  const std::vector<std::string> args =
      setup.args("Developer ID Installer", {"--timestamp=none"});
  CHECK_EQ(harness::runTool(args).status, 0);

  // A wrong password is not tried on it.
  setenv("OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD", "wrong", 1);
  CHECK_EQ(harness::runTool(args).status, 0);
  unsetenv("OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD");
}

TEST("--cert puts more certificates into the signature") {
  Setup setup;
  harness::makeCertificate("extra", "", "basicConstraints=CA:TRUE\n");
  harness::makeCertificate("more", "", "basicConstraints=CA:TRUE\n");
  REQUIRE(ut::writeFile(setup.keychain + "/extra.cer",
                        read(ut::tmpDir() + "/extra.der")));
  REQUIRE(ut::writeFile(setup.keychain + "/more.crt",
                        read(ut::tmpDir() + "/more.pem")));
  // One that the chain has already is not repeated.
  const harness::Result result = harness::runTool(setup.args(
      "Developer ID Installer",
      {"--timestamp=none", "--cert", "Test extra", "--cert=test MORE", "--cert",
       "Test Root CA"}));
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err,
                 "productsign: adding certificate \"Test Root CA\"\n"
                 "productsign: adding certificate \"Test extra\"\n"
                 "productsign: adding certificate \"Test more\"\n"
                 "productsign: Wrote");

  archive::XarSignatureDetail detail;
  CHECK(check(setup.output, setup.pki, detail) ==
        archive::XAR_SIGNATURE_VALID);
  REQUIRE(detail.certificates.size() == 5);
  CHECK_EQ(detail.certificates[3].commonName, "Test extra");
  CHECK_EQ(detail.certificates[4].commonName, "Test more");
  CHECK_EQ(detail.chain.size(), 3u);

  const harness::Result missing = harness::runTool(setup.args(
      "Developer ID Installer", {"--timestamp=none", "--cert", "Test ext"}));
  CHECK_EQ(missing.status, 1);
  CHECK_EQ(missing.err,
           "productsign: error: Test ext: no certificate found\n");
}

TEST("SOURCE_DATE_EPOCH makes the output reproducible") {
  Setup setup;
  setenv("SOURCE_DATE_EPOCH", "1700000000", 1);
  const std::vector<std::string> args =
      setup.args("Developer ID Installer", {"--timestamp=none"});
  REQUIRE(harness::runTool(args).status == 0);
  const std::string first = read(setup.output);
  REQUIRE(harness::runTool(args).status == 0);
  unsetenv("SOURCE_DATE_EPOCH");
  CHECK(read(setup.output) == first);
  CHECK(first.find("2023-11-14T22:13:20") == std::string::npos);
}

TEST("an invalid SOURCE_DATE_EPOCH is an error") {
  Setup setup;
  setenv("SOURCE_DATE_EPOCH", "soon", 1);
  const auto result = harness::runTool(
      setup.args("Developer ID Installer", {"--timestamp=none"}));
  unsetenv("SOURCE_DATE_EPOCH");
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err,
                 "SOURCE_DATE_EPOCH is not a number of seconds: \"soon\"");
  CHECK(!ut::pathExists(setup.output));
}

TEST("by default the CMS signature has a time-stamp of the authority") {
  harness::requireOpenSSL();
  Setup setup;
  const std::string tsa = harness::makeTestTSA();
  harness::TestTSAServer server(tsa, "reply");
  setenv("OSXCROSS_TOOLS_PRODUCTSIGN_TIMESTAMP_URL", server.getURL().c_str(),
         1);
  const harness::Result result =
      harness::runTool(setup.args("Developer ID Installer"));
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err,
                 "productsign: using timestamp authority for signature\n"
                 "productsign: signing product");
  archive::XarSignatureDetail detail;
  const archive::XarSignatureStatus status =
      check(setup.output, setup.pki, detail);
  // The authority of the test is not one of Apple's, so the signer is valid
  // but the time-stamp is not trusted.
  CHECK(status == archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK(detail.timestamp != 0);
  CHECK(detail.cmsValid);

  // DigiCert and Sectigo refuse a request with SHA-1, and one that names a
  // policy of Apple.
  const std::string request =
      harness::runOpenSSL({"ts", "-query", "-in", tsa + "/request-1.der",
                           "-text"})
          .out;
  CHECK_CONTAINS(request, "Hash Algorithm: sha256");
  CHECK_CONTAINS(request, "Policy OID: unspecified");

  // An authority that fails: an error and no output.
  unlink(setup.output.c_str());
  harness::TestTSAServer broken(tsa, "http:500");
  setenv("OSXCROSS_TOOLS_PRODUCTSIGN_TIMESTAMP_URL", broken.getURL().c_str(),
         1);
  const harness::Result failed =
      harness::runTool(setup.args("Developer ID Installer"));
  unsetenv("OSXCROSS_TOOLS_PRODUCTSIGN_TIMESTAMP_URL");
  CHECK_EQ(failed.status, 1);
  CHECK_CONTAINS(failed.err, "productsign: error: the timestamp service is "
                             "not available");
  CHECK(!ut::pathExists(setup.output));
}

TEST("a time-stamp service of the user, with http and https") {
  const std::string openssl = harness::requireOpenSSL();
  Setup setup;
  const std::string tsa = harness::makeTestTSA();
  const auto sign = [&](const std::string &url) {
    unlink(setup.output.c_str());
    return harness::runTool(
        setup.args("Developer ID Installer", {"--timestamp=" + url}));
  };
  const auto hasTimestamp = [&]() {
    archive::XarSignatureDetail detail;
    check(setup.output, setup.pki, detail);
    return detail.cmsValid && detail.timestamp != 0;
  };

  {
    harness::TestTSAServer server(tsa, "reply");
    CHECK_EQ(sign(server.getURL()).status, 0);
    CHECK(hasTimestamp());
  }

  {
    harness::TestTSAServer server(tsa, "reply");
    harness::WebServer proxy("proxy");
    ut::ScopedEnv list("no_proxy", nullptr);
    ut::ScopedEnv upperList("NO_PROXY", nullptr);
    ut::ScopedEnv variable("http_proxy",
                           ("127.0.0.1:" + proxy.getPort()).c_str());
    CHECK_EQ(sign(server.getURL()).status, 0);
    CHECK(hasTimestamp());
    CHECK_CONTAINS(proxy.getRequest(), "POST " + server.getURL());
  }

  if (tls::getBackends().empty()) {
    const harness::Result result = sign("https://localhost:1/ts");
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "productsign: error: https is not possible: "
                               "this program was built without TLS (");
    CHECK(!ut::pathExists(setup.output));
    SKIP("built without TLS");
  }

  const std::string web = harness::makeWebPKI();
  const std::string mode = "tsa:" + tsa + ":" + openssl;
  const std::string notValid =
      "productsign: error: the timestamp service is not available: "
      "localhost: the certificate of the server is not valid: ";
  ut::ScopedEnv proxy("https_proxy", nullptr);
  ut::ScopedEnv upperProxy("HTTPS_PROXY", nullptr);

  for (const tls::Backend *backend : tls::getBackends()) {
    ut::Context context(backend->getName());
    ut::ScopedEnv name("OSXCROSS_TOOLS_TLS", backend->getName());
    harness::WebServer server(mode, web + "/good.pem");

    {
      ut::ScopedEnv roots("SSL_CERT_FILE", (web + "/other-ca.pem").c_str());
      const harness::Result result = sign(server.getURL("/ts"));
      CHECK_EQ(result.status, 1);
      CHECK_CONTAINS(result.err, notValid);
      CHECK(!ut::pathExists(setup.output));
    }

    ut::ScopedEnv roots("SSL_CERT_FILE", (web + "/ca.pem").c_str());
    harness::WebServer wrong(mode, web + "/wrong.pem");
    const harness::Result result = sign(wrong.getURL("/ts"));
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, notValid);
    CHECK_EQ(wrong.getRequest(), "");
    CHECK(!ut::pathExists(setup.output));

    CHECK_EQ(server.getRequest(), "");
    CHECK_EQ(sign(server.getURL("/ts")).status, 0);
    CHECK(hasTimestamp());
    CHECK_CONTAINS(server.getRequest(), "POST /ts HTTP/1.1\n");
  }
}

TEST("a warning for a XAR archive that is not a package") {
  Setup setup;
  const std::vector<std::string> args =
      setup.args("Developer ID Installer", {"--timestamp=none"});
  const std::string warning =
      "productsign: warning: \"" + setup.input +
      "\" is a XAR archive but not a package: it has no Distribution or "
      "PackageInfo file\n";
  const harness::Result result = harness::runTool(args);
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, warning);

  for (const char *name : {"Distribution", "PackageInfo"}) {
    ut::Context context(name);
    const std::string content = "<x/>";
    REQUIRE(ut::writeFile(
        setup.input,
        harness::makeXar(harness::makeFileElement("1", name, 0, content),
                         content)));
    const harness::Result package = harness::runTool(args);
    CHECK_EQ(package.status, 0);
    CHECK(package.err.find("not a package") == std::string::npos);
  }
}

TEST("a warning for a stapled notarization ticket that is dropped") {
  Setup setup;
  const std::string plain = read(setup.input);
  const std::vector<std::string> args =
      setup.args("Developer ID Installer", {"--timestamp=none"});
  const std::string warning =
      "productsign: warning: the stapled notarization ticket of the input is "
      "not kept; the signed package has to be notarized again\n";
  CHECK(harness::runTool(args).err.find(warning) == std::string::npos);

  // As stapler appends it: an empty trailer of type 1, the ticket, and a
  // trailer of type 2 with its length.
  const std::string ticket = "s8ch of the ticket";
  const std::string stapled =
      plain + std::string("t8lr\1\0\1\0\0\0\0\0\0\0\0\0", 16) + ticket +
      std::string("t8lr\1\0\2\0\x12\0\0\0\0\0\0\0", 16);
  REQUIRE(ticket.size() == 0x12);
  REQUIRE(ut::writeFile(setup.input, stapled));
  const harness::Result result = harness::runTool(args);
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, warning);
  CHECK(read(setup.output).find(ticket) == std::string::npos);
}

TEST("an existing output is replaced and a damaged input is refused") {
  Setup setup;
  REQUIRE(ut::writeFile(setup.output, "old"));
  CHECK_EQ(harness::runTool(setup.args("Developer ID Installer",
                                       {"--timestamp=none"}))
               .status,
           0);
  CHECK(read(setup.output) != "old");

  const std::string junk = ut::tmpDir() + "/junk.pkg";
  REQUIRE(ut::writeFile(junk, "not a package at all"));
  const std::string copy = read(setup.output);
  harness::Result result = harness::runTool(
      {"--keychain", setup.keychain, "--sign", "Developer ID Installer",
       "--timestamp=none", junk, setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "productsign: error: Can't read input product "
                       "archive \"" + junk + "\"\n");
  CHECK(read(setup.output) == copy);
}

TEST("a signal removes the unfinished package") {
  const std::string output = ut::tmpDir() + "/out.pkg";

  for (int number : {SIGINT, SIGTERM, SIGHUP}) {
    ut::Context context(std::to_string(number));
    const pid_t child = fork();
    REQUIRE(child >= 0);

    if (!child) {
      {
        package::PackageOutput result(output, {});
        const uint8_t byte = 0;

        if (!result.write(&byte, 1) || raise(number) || result.write(&byte, 1))
          _exit(1);
      }

      _exit(1);
    }

    int status = 0;
    REQUIRE(waitpid(child, &status, 0) == child);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == number);
    std::vector<platform::DirectoryEntry> entries;
    REQUIRE(platform::listDirectory(ut::tmpDir(), entries));

    for (const platform::DirectoryEntry &entry : entries)
      CHECK(entry.name.find(".tmp-") == std::string::npos);

    CHECK(!ut::pathExists(output));
  }
}

TEST("the output must not be a file of the identity") {
  Setup setup;
  const std::string identity = setup.keychain + "/developer-id-installer.pem";
  const std::string before = read(identity);
  setup.output = identity;
  const harness::Result result = harness::runTool(
      setup.args("Developer ID Installer", {"--timestamp=none"}));
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "is the input");
  CHECK(read(identity) == before);
}
