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

// Signing with a certificate (codesign -s identity).

#include "common/base/util/bytes.h"
#include "harness/bundles.h"
#include "common/tests/harness/certificates.h"
#include "harness/csverify.h"
#include "common/tests/harness/openssl.h"
#include "harness/program.h"
#include "harness/signatures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"
#include "common/base/util/file.h"
#include "common/codesign/verify/cms.h"
#include "common/codesign/verify/macho.h"

namespace {

std::string sha1Of(const std::string &pem) {
  std::string out = harness::runOpenSSL({"x509", "-in", pem, "-noout",
                                         "-fingerprint", "-sha1"})
                        .out;
  std::string hex;

  for (char c : out.substr(out.find('=') + 1)) {
    if (isxdigit(static_cast<unsigned char>(c)))
      hex += static_cast<char>(tolower(c));
  }

  return hex;
}

} // unnamed namespace

TEST("an invalid SOURCE_DATE_EPOCH is an error") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  util::Bytes before, after;
  REQUIRE(util::readRegularFile(path, before));
  const ut::RunResult result = harness::runCodesign(
      {"-fs", pki.identityPEM, "--timestamp=none", path},
      {"SOURCE_DATE_EPOCH=253402300800"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "codesign: SOURCE_DATE_EPOCH is outside the years 0 to "
                       "9999: \"253402300800\"\n");
  REQUIRE(util::readRegularFile(path, after));
  CHECK(before == after);
}

TEST("a signing time of 0 is displayed") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  ut::RunResult result = harness::runCodesign(
      {"-fs", pki.identityPEM, "--timestamp=none", path},
      {"SOURCE_DATE_EPOCH=0"});
  REQUIRE(result.exitCode == 0);
  result = harness::runCodesign({"-dvv", path}, {"TZ=UTC"});
  CHECK_CONTAINS(result.err, "\nSigned Time=Jan 1, 1970 at 12:00:00 AM\n");
}

TEST("sign with a certificate, verify and display") {
  for (const char *keyType : {"rsa:2048", "ec:P-256", "ec:P-384"}) {
    ut::Context context(keyType);
    const harness::TestPKI pki = harness::makeTestPKI(keyType, keyType + 3);
    const std::string path = harness::copyMachO("arm64-exe", "tool");
    ut::RunResult result = harness::runCodesign(
        {"-f", "-s", pki.identityPEM, "-i", "com.example.tool", "-o",
         "runtime", path});
    REQUIRE(result.exitCode == 0);
    CHECK_EQ(result.err, "");

    const std::string cmsFile = pki.dir + "/cms.der";
    const std::string cdFile = pki.dir + "/cd.bin";
    const harness::SignatureCheck check = harness::checkSignature(
        path, {"--cms-out", cmsFile, "--cd-out", cdFile});
    CHECK_EQ(check.errors, "");
    CHECK_EQ(check.get("0.cd0.flags"), std::to_string(0x10000));
    // Apple's codesign takes the team ID only from certificates under
    // Apple's root, not from those of the test PKI.
    CHECK(!check.has("0.cd0.team"));
    CHECK_NE(check.get("0.cms_size"), "0");

    // The CMS signature covers the CodeDirectory for openssl, too.
    if (std::string(keyType).compare(0, 3, "rsa") == 0 ||
        harness::hasCMSWithECKeys()) {
      result = ut::runProcess({harness::requireOpenSSL(), "cms", "-verify",
                               "-binary", "-inform", "DER", "-in", cmsFile,
                               "-content", cdFile, "-CAfile", pki.rootPEM,
                               "-purpose", "any", "-out", pki.dir + "/out"},
                              {"PATH=/usr/bin:/bin"});
      CHECK_CONTAINS(result.err, "Verification successful");
    }

    result = harness::runCodesign({"-vv", path});
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                             ": satisfies its Designated Requirement\n");

    result = harness::runCodesign({"-dvv", path});
    CHECK_CONTAINS(result.err,
                   "Authority=Developer ID Application: Test (TEAM123456)\n"
                   "Authority=Test Developer ID CA\n"
                   "Authority=Test Root CA\n"
                   "Signed Time=");
    CHECK_CONTAINS(result.err, "TeamIdentifier=not set\n");
    CHECK_CONTAINS(result.err, "Internal requirements count=1 size=");

    // As with Apple's codesign, -dv has the signing time but not the
    // certificates.
    result = harness::runCodesign({"-dv", path});
    CHECK_NOT_CONTAINS(result.err, "Authority=");
    CHECK_CONTAINS(result.err, "\nSigned Time=");

    result = harness::runCodesign({"-d", "-r-", path});
    CHECK_EQ(result.out, "designated => identifier \"com.example.tool\" and "
                         "certificate root = H\"" +
                             sha1Of(pki.rootPEM) + "\"\n");

    result = harness::runCodesign(
        {"-d", "--extract-certificates=" + pki.dir + "/cert", path});
    std::string first;
    REQUIRE(ut::readFile(pki.dir + "/cert0", first));
    // OpenSSL 3 and LibreSSL write the names in different forms.
    CHECK_CONTAINS(harness::runOpenSSL({"x509", "-inform", "DER", "-in",
                                        pki.dir + "/cert0", "-noout",
                                        "-subject"})
                       .out,
                   "CN=Developer ID Application: Test (TEAM123456)");
    CHECK(ut::pathExists(pki.dir + "/cert2"));
  }
}

TEST("a changed CMS signature is found") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("x86_64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", pki.identityPEM, path}).exitCode == 0);

  std::string data;
  REQUIRE(ut::readFile(path, data));
  const harness::SignatureCheck check = harness::checkSignature(path);
  // The signature of the signer comes before the three end-of-contents
  // markers (6 bytes) that close the CMS blob.
  const size_t end = std::stoul(check.get("0.dataoff")) +
                     std::stoul(check.get("0.superblob_size"));
  data[end - 10] ^= 1;
  REQUIRE(ut::writeFile(path, data));

  // Apple's codesign does not say which part is wrong.
  const ut::RunResult result = harness::runCodesign({"-vvvv", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": invalid signature (code or signature have "
                              "been modified)\nIn architecture: x86_64\n");

  verify::Options options;
  options.verifyCMS = verify::verifyCMS;
  CHECK_EQ(verify::verifyMachO(util::toBytes(data), options).detail,
           "the CMS signature is not valid");

  // Apple's codesign on macOS 26 shows neither the certificates nor the
  // signing time, and extracts no certificates.
  const ut::RunResult display = harness::runCodesign(
      {"-dvvv", "--extract-certificates=" + pki.dir + "/cert", path});
  CHECK_EQ(display.exitCode, 0);
  CHECK_CONTAINS(display.err, "\nAuthority=(unavailable)\nInfo.plist=");
  CHECK_NOT_CONTAINS(display.err, "Time");
  CHECK(!ut::pathExists(pki.dir + "/cert0"));
}

TEST("the certificates of a CMS signature of other code do not count") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string good = harness::copyMachO("arm64-exe", "good");
  const std::string forged = harness::copyMachO("x86_64-exe", "forged");
  const std::string requirement =
      "identifier com.example.tool and certificate root = H\"" +
      sha1Of(pki.rootPEM) + "\"";

  for (const std::string &path : {good, forged})
    REQUIRE(harness::runCodesign({"-s", pki.identityPEM, "-i",
                                  "com.example.tool", path})
                .exitCode == 0);

  ut::RunResult result = harness::runCodesign({"-v", "-R=" + requirement,
                                               good});
  CHECK_EQ(result.exitCode, 0);

  // The CMS signature of an ad hoc signature is not checked. As with
  // Apple's codesign on macOS 26, the signature is valid but has no
  // certificates.
  const std::vector<blob::Entry> goodBlobs = harness::readBlobs(good);
  const blob::Entry *cms =
      blob::find(goodBlobs, signature::SlotSignature);
  REQUIRE(cms);
  std::vector<blob::Entry> blobs = harness::readBlobs(forged);
  harness::setBlob(blobs, signature::SlotSignature, cms->payload);
  harness::editDirectory(blobs, [](signature::CodeDirectory &directory) {
    directory.flags |= signature::FlagAdhoc;
  });
  harness::writeBlobs(forged, blobs);
  result = harness::runCodesign({"-v", forged});
  CHECK_EQ(result.exitCode, 0);
  result = harness::runCodesign({"-v", "-R=" + requirement, forged});
  CHECK_EQ(result.exitCode, 3);
  CHECK_EQ(result.err, "test-requirement: code failed to satisfy specified "
                       "code requirement(s)\n");
}

TEST("the CodeDirectory that identifies the code decides on the CMS") {
  // Measured with Apple's codesign on macOS 26: with several
  // CodeDirectories, the flag adhoc of the SHA-256 one counts.
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string requirement =
      "-R=certificate root = H\"" + sha1Of(pki.rootPEM) + "\"";

  for (bool adhocPrimary : {true, false}) {
    ut::Context context(adhocPrimary ? "primary" : "alternate");
    const std::string path = harness::copyMachO("arm64-exe", "tool");
    REQUIRE(harness::runCodesign({"-s", pki.identityPEM,
                                  "--digest-algorithm=sha1,sha256", path})
                .exitCode == 0);
    std::vector<blob::Entry> blobs = harness::readBlobs(path);
    harness::editDirectory(
        blobs,
        [](signature::CodeDirectory &directory) {
          directory.flags |= signature::FlagAdhoc;
        },
        adhocPrimary ? signature::SlotCodeDirectory
                     : signature::SlotAlternateCodeDirectories);
    harness::writeBlobs(path, blobs);

    // The signer did not sign the changed CodeDirectory.
    CHECK_EQ(harness::runCodesign({"-v", requirement, path}).exitCode,
             adhocPrimary ? 1 : 3);

    harness::signBlobs(blobs, harness::readIdentity(pki.identityPEM));
    harness::writeBlobs(path, blobs);
    CHECK_EQ(harness::runCodesign({"-v", requirement, path}).exitCode,
             adhocPrimary ? 0 : 3);
  }
}

TEST("the CDHashes in the signed attributes") {
  // Measured with Apple's codesign on macOS 26.
  const harness::TestPKI pki = harness::makeTestPKI();
  const x509::Identity identity = harness::readIdentity(pki.identityPEM);
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", pki.identityPEM,
                                "--digest-algorithm=sha1,sha256", path})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
  const std::vector<blob::Entry> original = harness::readBlobs(path);

  const auto verify = [&](
      const std::function<void(std::vector<cms::CodeDirectoryHash> &)>
          &edit) {
    std::vector<blob::Entry> blobs = original;
    harness::signBlobs(blobs, identity, edit);
    harness::writeBlobs(path, blobs);
    return harness::runCodesign({"-v", path}).exitCode;
  };

  CHECK_EQ(verify(nullptr), 0);
  // Only the attribute with the complete hashes shows that.
  CHECK_EQ(verify([](std::vector<cms::CodeDirectoryHash> &hashes) {
             hashes[1].hash.back() ^= 1;
           }),
           1);
  CHECK_EQ(verify([](std::vector<cms::CodeDirectoryHash> &hashes) {
             hashes[1].hash.front() ^= 1;
           }),
           1);
  CHECK_EQ(verify([](std::vector<cms::CodeDirectoryHash> &hashes) {
             hashes.pop_back();
           }),
           1);
  CHECK_EQ(verify([](std::vector<cms::CodeDirectoryHash> &hashes) {
             hashes.push_back(hashes.back());
           }),
           1);
}

TEST("CMS signatures of openssl") {
  // Measured with Apple's codesign on macOS 26.
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", pki.identityPEM, path}).exitCode == 0);
  std::vector<blob::Entry> blobs = harness::readBlobs(path);

  const auto verify = [&](const std::vector<std::string> &options) {
    std::vector<std::string> command = {
        "cms", "-sign", "-binary", "-md", "sha256", "-outform", "DER",
        "-signer", pki.leafPEM, "-inkey", pki.leafKey, "-certfile",
        pki.dir + "/chain.pem"};
    command.insert(command.end(), options.begin(), options.end());
    harness::setBlob(
        blobs, signature::SlotSignature,
        blob::make(blob::MagicBlobWrapper,
                   util::toBytes(harness::runOpenSSL(
                                     command,
                                     util::toString(blobs.front().payload))
                                     .out)));
    harness::writeBlobs(path, blobs);
    return harness::runCodesign({"-v", path}).exitCode;
  };

  CHECK_EQ(verify({}), 0);
  // With the CodeDirectory as encapsulated content.
  CHECK_EQ(verify({"-nodetach"}), 1);

  // Without signed attributes, as Xcode 6 and 7 wrote some signatures.
  CHECK_EQ(verify({"-noattr"}), 0);
  CHECK_CONTAINS(harness::runCodesign({"-dvv", path}).err,
                 "Authority=Developer ID Application: Test (TEAM123456)\n");
  harness::editDirectory(blobs, [](signature::CodeDirectory &directory) {
    directory.flags |= signature::FlagRuntime;
  });
  harness::writeBlobs(path, blobs);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);

  // An additional CodeDirectory that nobody signed must not say anything
  // else. Apple's codesign accepts other flags in it.
  REQUIRE(harness::runCodesign({"-f", "-s", pki.identityPEM,
                                "--digest-algorithm=sha1,sha256", path})
              .exitCode == 0);
  blobs = harness::readBlobs(path);
  CHECK_EQ(verify({"-noattr"}), 0);
  harness::editDirectory(
      blobs,
      [](signature::CodeDirectory &directory) {
        directory.flags |= signature::FlagRuntime;
      },
      signature::SlotAlternateCodeDirectories);
  harness::writeBlobs(path, blobs);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);
}

TEST("the certificate chain must be valid for code signing") {
  // All cases were measured with Apple's codesign on macOS 26, except the
  // issuer for TLS servers, which it accepts.
  harness::requireOpenSSL();
  const std::string ca = "basicConstraints=critical,CA:TRUE\n";
  const std::string caUsage = "keyUsage=critical,keyCertSign\n";
  const std::string usage = "keyUsage=critical,digitalSignature\n";
  const std::string purpose = "extendedKeyUsage=critical,codeSigning\n";
  const std::string leaf =
      "basicConstraints=critical,CA:FALSE\n" + usage + purpose;
  harness::makeCertificate("root", "", ca + caUsage);
  harness::makeCertificate("plainroot", "", caUsage);
  harness::makeCertificate("developer", "root", leaf);
  harness::makeCertificate("noconstraints", "root", caUsage);
  harness::makeCertificate("nocertsign", "root", ca + usage);
  harness::makeCertificate("pathlen", "root",
                           "basicConstraints=critical,CA:TRUE,pathlen:0\n");
  harness::makeCertificate("below", "pathlen", ca + caUsage);
  harness::makeCertificate("tls", "root",
                           ca + caUsage + "extendedKeyUsage=serverAuth\n");
  harness::makeCertificate("int", "root", ca + caUsage);

  struct Case {
    const char *name;
    std::vector<std::string> issuers; // of the signer, up to the root
    std::string extensions;
    const char *error; // empty: valid
  };
  const std::vector<Case> cases = {
      {"good", {"int", "root"}, leaf, ""},
      {"commitment", {"root"}, "keyUsage=nonRepudiation\n" + purpose, ""},
      {"casigner", {"root"}, ca + usage + purpose, ""},
      {"self", {}, usage + purpose, ""},
      {"known",
       {"root"},
       leaf + "1.2.840.113635.100.6.1.99=critical,ASN1:NULL\n",
       ""},
      // A developer who issues a certificate for another name.
      {"bydeveloper",
       {"developer", "root"},
       leaf,
       "\"Test developer\" is not a certification authority"},
      {"byplain",
       {"noconstraints", "root"},
       leaf,
       "\"Test noconstraints\" is not a certification authority"},
      {"plain",
       {"plainroot"},
       leaf,
       "\"Test plainroot\" is not a certification authority"},
      {"nosign",
       {"nocertsign", "root"},
       leaf,
       "\"Test nocertsign\" may not sign certificates"},
      {"long",
       {"below", "pathlen", "root"},
       leaf,
       "\"Test pathlen\" allows a shorter path"},
      {"bytls",
       {"tls", "root"},
       leaf,
       "\"Test tls\" is not valid for the purpose 1.3.6.1.5.5.7.3.3"},
      {"nousage",
       {"root"},
       purpose,
       "the signer \"Test nousage\" may not make digital signatures"},
      {"nopurpose",
       {"root"},
       usage,
       "the signer \"Test nopurpose\" is not valid for the purpose "
       "1.3.6.1.5.5.7.3.3"},
      {"server",
       {"root"},
       usage + "extendedKeyUsage=serverAuth\n",
       "the signer \"Test server\" is not valid for the purpose "
       "1.3.6.1.5.5.7.3.3"},
      {"unknown",
       {"root"},
       leaf + "1.2.3.4=critical,ASN1:NULL\n",
       "\"Test unknown\" has an unsupported critical extension 1.2.3.4"},
      {"noroot",
       {"int"},
       leaf,
       "the root certificate is not in the CMS signature"},
  };
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", harness::makeTestPKI().identityPEM,
                                path})
              .exitCode == 0);
  const std::vector<blob::Entry> original = harness::readBlobs(path);

  for (const Case &test : cases) {
    ut::Context context(test.name);
    const std::string d = ut::tmpDir() + "/";
    harness::makeCertificate(
        test.name, test.issuers.empty() ? "" : test.issuers.front(),
        test.extensions);
    std::string pem;

    for (const std::string &file :
         {test.name + std::string(".key"), test.name + std::string(".pem")}) {
      std::string text;
      REQUIRE(ut::readFile(d + file, text));
      pem += text;
    }

    for (const std::string &issuer : test.issuers) {
      std::string text;
      REQUIRE(ut::readFile(d + issuer + ".pem", text));
      pem += text;
    }

    REQUIRE(ut::writeFile(d + "identity.pem", pem));
    std::vector<blob::Entry> blobs = original;
    harness::signBlobs(blobs, harness::readIdentity(d + "identity.pem"));
    harness::writeBlobs(path, blobs);

    const ut::RunResult result = harness::runCodesign({"-v", path});
    const ut::RunResult shown = harness::runCodesign({"-dvv", path});

    if (!*test.error) {
      CHECK_EQ(result.exitCode, 0);
      CHECK_EQ(result.err, "");
      CHECK_CONTAINS(shown.err, "Authority=Test " + std::string(test.name));
    } else {
      CHECK_EQ(result.exitCode, 1);
      CHECK_CONTAINS(result.err, ": CSSMERR_TP_NOT_TRUSTED (" +
                                     std::string(test.error) + ")\n");
      CHECK_CONTAINS(shown.err, "Authority=(unavailable)\n");
    }
  }
}

TEST("expired certificates and the flag expires") {
  harness::requireOpenSSL();

  if (!harness::isOpenSSL3() ||
      harness::runOpenSSL({"req", "-help"}).err.find("-not_before") ==
          std::string::npos)
    SKIP("openssl req has no -not_before");

  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string leaf = harness::makeLeaf(
      pki, "old", {"-not_before", "20200101000000Z", "-not_after",
                   "20210101000000Z", "-extfile", pki.dir + "/leaf.ext"});
  std::string pem;

  for (const std::string &file : {leaf + ".key", leaf + ".pem",
                                  pki.intermediatePEM, pki.rootPEM}) {
    std::string text;
    REQUIRE(ut::readFile(file, text));
    pem += text;
  }

  const std::string expired = pki.dir + "/expired.pem";
  REQUIRE(ut::writeFile(expired, pem));
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", pki.identityPEM, path}).exitCode == 0);
  const std::vector<blob::Entry> original = harness::readBlobs(path);

  for (bool force : {false, true}) {
    std::vector<blob::Entry> blobs = original;
    harness::editDirectory(
        blobs, [force](signature::CodeDirectory &directory) {
          if (force)
            directory.flags |= signature::FlagForceExpiration;
        });
    harness::signBlobs(blobs, harness::readIdentity(pki.identityPEM));
    harness::writeBlobs(path, blobs);
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);

    harness::signBlobs(blobs, harness::readIdentity(expired));
    harness::writeBlobs(path, blobs);
    const ut::RunResult result = harness::runCodesign({"-v", path});
    CHECK_EQ(result.exitCode, force ? 1 : 0);
    CHECK_EQ(result.err,
             !force ? std::string()
                    : path + ": CSSMERR_TP_CERT_EXPIRED (\"Developer ID "
                             "Application: Test (TEAM123456)\" has "
                             "expired)\nIn architecture: arm64\n");
  }
}

TEST("a bundle signed with a certificate") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string app = harness::makeMacApp();
  ut::RunResult result =
      harness::runCodesign({"-s", pki.identityPEM, "--deep", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");

  result = harness::runCodesign({"-v", "--deep", "-v", app});
  CHECK_EQ(result.exitCode, 0);

  std::string resources;
  REQUIRE(ut::readFile(app + "/Contents/_CodeSignature/CodeResources",
                       resources));
  CHECK_CONTAINS(resources, "<string>identifier \"com.example.lib\" and "
                            "certificate root = H\"" +
                                sha1Of(pki.rootPEM) + "\"</string>");
}

TEST("Apple's kinds of developer certificates under another root") {
  // Measured with Apple's codesign on macOS 26 and the identities of
  // mkpki.sh: no team ID, as the root is not Apple's, and a designated
  // requirement with the leaf, whose organization differs from the one
  // of the intermediate.
  const std::string pki = harness::makeApplePKI();
  const struct {
    const char *kind, *name, *intermediate;
  } kinds[] = {
      {"development", "Apple Development: Test Person (PERSON1234)",
       "Test Worldwide Developer Relations CA"},
      {"development-ec", "Apple Development: EC Person (PERSON5678)",
       "Test Worldwide Developer Relations CA"},
      {"distribution", "Apple Distribution: Test Org (TEAM123456)",
       "Test Worldwide Developer Relations CA"},
      {"iphone-distribution", "iPhone Distribution: Test Org (TEAM123456)",
       "Test Worldwide Developer Relations CA"},
      {"developer-id", "Developer ID Application: Test Org (TEAM123456)",
       "Test Developer ID CA"},
  };

  for (const auto &entry : kinds) {
    ut::Context context(entry.kind);
    const std::string path = harness::copyMachO("arm64-ios", entry.kind);
    ut::RunResult result = harness::runCodesign(
        {"-s", entry.name, "--keychain", pki, "-i", "com.example.app", path});
    REQUIRE(result.exitCode == 0);
    CHECK_EQ(result.err, "");

    result = harness::runCodesign({"-dvv", path});
    CHECK_CONTAINS(result.err, std::string("Authority=") + entry.name +
                                   "\nAuthority=" + entry.intermediate +
                                   "\nAuthority=Test Root CA\n");
    CHECK_CONTAINS(result.err, "TeamIdentifier=not set\n");

    result = harness::runCodesign({"-d", "-r-", path});
    CHECK_EQ(result.out,
             "designated => identifier \"com.example.app\" and certificate "
             "leaf = H\"" +
                 sha1Of(pki + "/" + entry.kind + ".pem") + "\"\n");

    result = harness::runCodesign({"-v", path});
    CHECK_EQ(result.exitCode, 0);
  }
}
