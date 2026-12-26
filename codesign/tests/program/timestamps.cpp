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

// codesign --timestamp against the local authority of tsa.py serve. The
// messages and the default of each kind of identity were measured with
// Apple's codesign on macOS 26.

#include <algorithm>
#include <cstdlib>

#include "common/base/util/bytes.h"
#include "harness/bundles.h"
#include "common/tests/harness/certificates.h"
#include "harness/csverify.h"
#include "common/tests/harness/openssl.h"
#include "harness/program.h"
#include "harness/signatures.h"
#include "common/tests/harness/timestamps.h"
#include "common/tests/harness/web-server.h"
#include "identity/identity.h"
#include "test-framework/files.h"
#include "test-framework/test.h"
#include "common/crypto/crypto.h"
#include "common/crypto/der/der.h"
#include "common/crypto/x509/x509.h"
#include "common/tls/tls.h"

namespace {

std::string readText(const std::string &path) {
  std::string data;
  REQUIRE(ut::readFile(path, data));
  return data;
}

x509::Certificate readCertificate(const std::string &pem) {
  std::vector<std::pair<std::string, util::Bytes>> blocks;
  x509::Certificate certificate;
  std::string error;
  REQUIRE(x509::parsePEM(readText(pem), blocks, error));
  REQUIRE(!blocks.empty());
  REQUIRE(x509::parseCertificate(blocks.front().second, certificate, error));
  return certificate;
}

} // unnamed namespace

TEST("sign with a time-stamp") {
  const std::string pki = harness::makeApplePKI();
  const std::string tsa = harness::makeTestTSA();
  harness::TestTSAServer server(tsa, "reply");
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  ut::RunResult result = harness::runCodesign(
      {"-s", pki + "/development-identity.pem",
       "--timestamp=" + server.getURL(), path});
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(result.err, "");
  REQUIRE(server.getRequestCount() == 1);

  const std::string head = readText(tsa + "/request-1.txt");
  CHECK_CONTAINS(head, "POST /ts HTTP/1.1\n");
  CHECK_CONTAINS(head, "Content-Type: application/timestamp-query\n");

  // DigiCert and Sectigo refuse a request with the policy of Apple's codesign.
  CHECK_CONTAINS(harness::runOpenSSL({"ts", "-query", "-in",
                                      tsa + "/request-1.der", "-text"})
                     .out,
                 "Policy OID: unspecified");

  // The token of the reply is in the CMS signature, and openssl accepts it
  // for the request.
  const std::string cmsFile = ut::tmpDir() + "/cms.der";
  const harness::SignatureCheck check =
      harness::checkSignature(path, {"--cms-out", cmsFile});
  CHECK_EQ(check.errors, "");
  harness::runOpenSSL({"ts", "-reply", "-in", tsa + "/reply.tsr",
                       "-token_out", "-out", tsa + "/token.der"});
  const std::string token = readText(tsa + "/token.der");
  const std::string cms = readText(cmsFile);
  CHECK(std::search(cms.begin(), cms.end(), token.begin(), token.end()) !=
        cms.end());
  // LibreSSL takes no certificate that is not a CA as the trusted one.
  if (harness::isOpenSSL3())
    harness::runOpenSSL({"ts", "-verify", "-in", tsa + "/reply.tsr",
                         "-queryfile", tsa + "/request-1.der", "-CAfile",
                         tsa + "/tsa.pem"});

  result = harness::runCodesign({"-dvv", path});
  CHECK_CONTAINS(result.err, "\nTimestamp=");
  CHECK_NOT_CONTAINS(result.err, "Signed Time=");
  result = harness::runCodesign({"-v", "--strict", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");

  // Chunked replies, too.
  harness::TestTSAServer chunked(tsa, "chunked");
  result = harness::runCodesign(
      {"-f", "-s", pki + "/development-identity.pem",
       "--timestamp=" + chunked.getURL(), path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": replacing existing signature\n");
}

TEST("time-stamps by kind of identity") {
  const std::string pki = harness::makeApplePKI();
  const std::string tsa = harness::makeTestTSA();
  harness::TestTSAServer server(tsa, "reply");
  const std::string path = harness::copyMachO("arm64-exe", "tool");

  // Apple's codesign time-stamps Developer ID signatures by default, with
  // its own service, and never ad-hoc ones.
  CHECK(identity::isTimestampedByDefault(
      {readCertificate(pki + "/developer-id.pem")}));

  for (const char *kind : {"development", "distribution",
                           "iphone-distribution"}) {
    ut::Context context(kind);
    CHECK(!identity::isTimestampedByDefault(
        {readCertificate(pki + "/" + kind + ".pem")}));
  }

  CHECK_EQ(std::string(identity::DefaultTimestampURL),
           "http://timestamp.apple.com/ts01");

  ut::RunResult result = harness::runCodesign(
      {"-s", "-", "--timestamp=" + server.getURL(), path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(server.getRequestCount(), 0);
  result = harness::runCodesign({"-dvv", path});
  CHECK_NOT_CONTAINS(result.err, "Timestamp=");

  result = harness::runCodesign({"-f", "-s",
                                 pki + "/developer-id-identity.pem",
                                 "--timestamp=none", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(server.getRequestCount(), 0);
  result = harness::runCodesign({"-dvv", path});
  CHECK_NOT_CONTAINS(result.err, "Timestamp=");
  CHECK_CONTAINS(result.err, "Signed Time=");
}

TEST("time-stamp URLs that are not HTTP") {
  const std::string pki = harness::makeApplePKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");

  for (const char *url : {"--timestamp=", "--timestamp=ftp://127.0.0.1/ts",
                          "--timestamp=not a url"}) {
    for (const char *identity : {"-", "development-identity.pem"}) {
      ut::Context context(std::string(url) + " " + identity);
      const ut::RunResult result = harness::runCodesign(
          {"-s", *identity == '-' ? "-" : pki + "/" + identity, url, path});
      CHECK_EQ(result.exitCode, 1);
      CHECK_EQ(result.err, "Only HTTP timestamp URLs are supported\n");
    }
  }

  CHECK_EQ(harness::runCodesign({"-v", path}).err,
           path + ": code object is not signed at all\n"
                  "In architecture: arm64\n");
}

TEST("a time-stamp over https") {
  const std::string pki = harness::makeApplePKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string identity = pki + "/development-identity.pem";

  if (tls::getBackends().empty()) {
    const ut::RunResult result = harness::runCodesign(
        {"-s", identity, "--timestamp=https://localhost:1/ts", path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_CONTAINS(result.err, "codesign: https is not possible: this program "
                               "was built without TLS (");
    SKIP("built without TLS");
  }

  const std::string web = harness::makeWebPKI();
  const std::string tsa = harness::makeTestTSA();
  const std::string mode = "tsa:" + tsa + ":" + harness::requireOpenSSL();
  const std::string unsignedCode = readText(path);

  for (const tls::Backend *backend : tls::getBackends()) {
    ut::Context context(backend->getName());
    const std::string name =
        std::string("OSXCROSS_TOOLS_TLS=") + backend->getName();
    REQUIRE(ut::writeFile(path, unsignedCode, 0755));

    const auto sign = [&](const std::string &url, const std::string &roots) {
      return harness::runCodesign(
          {"-s", identity, "--timestamp=" + url, path},
          {name, "SSL_CERT_FILE=" + web + "/" + roots});
    };
    const std::string notAvailable =
        path + ": The timestamp service is not available. (localhost: the "
               "certificate of the server is not valid: ";

    {
      harness::WebServer wrong(mode, web + "/wrong.pem");
      const ut::RunResult result = sign(wrong.getURL("/ts"), "ca.pem");
      CHECK_EQ(result.exitCode, 1);
      CHECK_CONTAINS(result.err, notAvailable);
      CHECK_EQ(wrong.getRequest(), "");
    }

    harness::WebServer server(mode, web + "/good.pem");
    ut::RunResult result = sign(server.getURL("/ts"), "other-ca.pem");
    CHECK_EQ(result.exitCode, 1);
    CHECK_CONTAINS(result.err, notAvailable);
    CHECK_EQ(server.getRequest(), "");

    // Another server is not asked, neither with http nor with https.
    harness::TestTSAServer plain(tsa, "reply");
    const std::string redirect = ut::tmpDir() + "/redirect";
    REQUIRE(ut::writeFile(redirect, "HTTP/1.1 302 Found\r\nLocation: " +
                                        plain.getURL() +
                                        "\r\nContent-Length: 0\r\n\r\n"));
    harness::WebServer redirecting("file:" + redirect, web + "/good.pem");
    result = sign(redirecting.getURL("/ts"), "ca.pem");
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, path + ": The timestamp service is not available. "
                                "(the server answered with the HTTP status "
                                "302)\n");
    CHECK_EQ(plain.getRequestCount(), 0);
    CHECK(readText(path) == unsignedCode);

    result = sign(server.getURL("/ts"), "ca.pem");
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.err, "");
    CHECK_CONTAINS(server.getRequest(), "POST /ts HTTP/1.1\n");
    CHECK_CONTAINS(harness::runCodesign({"-dvv", path}).err, "\nTimestamp=");
    CHECK_EQ(harness::runCodesign({"-v", "--strict", path}).exitCode, 0);
  }

  const ut::RunResult result = harness::runCodesign(
      {"-s", identity, "--timestamp=https://localhost:1/ts", path},
      {"OSXCROSS_TOOLS_TLS=other"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "codesign: https is not possible: ");
}

TEST("time-stamp authorities that fail") {
  const std::string pki = harness::makeApplePKI();
  const std::string tsa = harness::makeTestTSA();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string notAvailable = "The timestamp service is not available.";
  const std::string rejected = "A timestamp transaction was rejected.";
  const struct {
    const char *mode;
    std::string message;
  } cases[] = {
      {"http:404", notAvailable},
      {"http:500", notAvailable},
      {"garbage", notAvailable},
      {"close", notAvailable},
      {"status:0", "The timestamp data submitted has the wrong format."},
      {"status:2", rejected},
      {"status:3", "A timestamp transaction is waiting."},
      {"badnonce", rejected},
      {"badimprint", "The timestamp was not valid."},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.mode);
    harness::TestTSAServer server(tsa, entry.mode);
    const ut::RunResult result = harness::runCodesign(
        {"-s", pki + "/development-identity.pem",
         "--timestamp=" + server.getURL(), path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, path + ": " + entry.message + "\n");
    CHECK_EQ(harness::runCodesign({"-v", path}).err,
             path + ": code object is not signed at all\n"
                    "In architecture: arm64\n");
  }
}

TEST("the validity of certificates at the time of a token") {
  harness::requireOpenSSL();

  if (!harness::isOpenSSL3() ||
      harness::runOpenSSL({"req", "-help"}).err.find("-not_before") ==
          std::string::npos)
    SKIP("openssl req has no -not_before");

  const std::string tsa = harness::makeTestTSA(
      "old", {"19600101000000Z", "20600101000000Z"});
  const harness::TestPKI pki = harness::makeTestPKI();
  const x509::Identity identity = harness::readIdentity(pki.identityPEM);
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", pki.identityPEM, path}).exitCode == 0);
  std::vector<blob::Entry> blobs = harness::readBlobs(path);

  // The start of 1970 is a time like any other.
  for (const char *time : {"20000101000000Z", "19700101000000Z",
                           "19650101000000Z"}) {
    ut::Context context(time);
    harness::signBlobs(
        blobs, identity, nullptr,
        [&](const util::Bytes &signature, util::Bytes &token,
            std::string &) {
          const util::Bytes info = der::sequence({
              der::integer(1),
              der::oid("1.2.3.4.5.6"),
              der::sequence({der::sequence({der::oid("2.16.840.1.101.3.4.2.1"),
                                            der::null()}),
                             der::octetString(crypto::hash(crypto::SHA256,
                                                           signature))}),
              der::integer(1),
              der::encode(der::TagGeneralizedTime, util::toBytes(time)),
          });
          token = util::toBytes(
              harness::runOpenSSL({"cms", "-sign", "-binary", "-md", "sha256",
                                   "-nodetach", "-econtent_type",
                                   "1.2.840.113549.1.9.16.1.4", "-signer",
                                   tsa + "/tsa.pem", "-inkey",
                                   tsa + "/tsa.key", "-outform", "DER"},
                                  util::toString(info))
                  .out);
          return true;
        });
    harness::writeBlobs(path, blobs);
    const ut::RunResult result = harness::runCodesign({"-v", path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_CONTAINS(result.err, ": CSSMERR_TP_CERT_EXPIRED (\"Developer ID "
                               "Application: Test (TEAM123456)\" is not "
                               "valid yet)\n");
  }
}

TEST("a signature that would not be valid is not written") {
  const std::string openssl = harness::requireOpenSSL();

  if (ut::runProcess({openssl, "x509", "-help"}, {"PATH=/usr/bin:/bin"})
          .err.find("-not_after") == std::string::npos)
    SKIP("openssl x509 has no -not_before and -not_after (OpenSSL 3.4)");

  // The certificate of the issuer has expired.
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string d = pki.dir + "/";
  harness::runOpenSSL({"x509", "-req", "-in", d + "int.csr", "-CA",
                       pki.rootPEM, "-CAkey", d + "root.key", "-set_serial",
                       "4", "-extfile", d + "int.ext", "-not_before",
                       "20150101000000Z", "-not_after", "20160101000000Z",
                       "-out", d + "old.pem"});
  const std::string file = d + "old-identity.pem";
  REQUIRE(ut::writeFile(file, readText(pki.leafKey) + readText(pki.leafPEM) +
                                  readText(d + "old.pem") +
                                  readText(pki.rootPEM)));

  const std::string tsa = harness::makeTestTSA();
  harness::TestTSAServer server(tsa, "reply");
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string before = readText(path);
  ut::RunResult result = harness::runCodesign(
      {"-s", file, "--timestamp=" + server.getURL(), path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(server.getRequestCount(), 1);
  CHECK_EQ(result.err, path + ": the new signature would not be valid: "
                              "\"Test Developer ID CA\" has expired\n");
  CHECK(readText(path) == before);

  result = harness::runCodesign({"-s", file, "--timestamp=none", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
}

TEST("a public time-stamp authority") {
  const char *url = getenv("CODESIGN_TEST_TIMESTAMP_URL");

  if (!url || !*url)
    SKIP("CODESIGN_TEST_TIMESTAMP_URL is not set");

  const std::string pki = harness::makeApplePKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  ut::RunResult result = harness::runCodesign(
      {"-s", pki + "/developer-id-identity.pem",
       std::string("--timestamp=") + url, path});
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(result.err, "");
  result = harness::runCodesign({"-dvv", path});
  CHECK_CONTAINS(result.err, "\nTimestamp=");
  CHECK_EQ(harness::runCodesign({"-v", "--strict", path}).exitCode, 0);
}

TEST("a bundle dry run signs with the identity and requests a time-stamp") {
  const std::string app = harness::makeMacApp();
  const std::string pki = harness::makeApplePKI();
  const std::string tsa = harness::makeTestTSA();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  const std::string main = app + "/Contents/MacOS/App";
  const std::string original = readText(main);
  harness::TestTSAServer server(tsa, "reply");
  const auto result = harness::runCodesign(
      {"-fs", pki + "/development-identity.pem", "--dryrun",
       "--timestamp=" + server.getURL(), app});
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(server.getRequestCount(), 1);
  CHECK(readText(main) == original);
}

TEST("a rejected time-stamp leaves the previous bundle signature valid") {
  const std::string app = harness::makeMacApp();
  const std::string pki = harness::makeApplePKI();
  const std::string tsa = harness::makeTestTSA();
  const std::string main = app + "/Contents/MacOS/App";
  const std::string seal = app + "/Contents/_CodeSignature/CodeResources";
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  const std::string original = readText(main);
  const std::string resources = readText(seal);

  // SHA-1 adds a second hash to files2. An early write of CodeResources
  // would invalidate the SHA-256 signature that is still in the executable.
  harness::TestTSAServer server(tsa, "status:2");
  const auto result = harness::runCodesign(
      {"-fs", pki + "/development-identity.pem", "--digest-algorithm=sha1,sha1",
       "--timestamp=" + server.getURL(), app});
  REQUIRE(result.exitCode == 1);
  CHECK_CONTAINS(result.err, "A timestamp transaction was rejected.");
  CHECK(readText(main) == original);
  CHECK(readText(seal) == resources);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);
}
