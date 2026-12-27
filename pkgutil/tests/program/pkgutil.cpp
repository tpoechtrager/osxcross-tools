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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sstream>

#include "common/base/util/text.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/xar-sign.h"
#include "common/formats/archive/xar.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/tickets.h"
#include "common/tests/harness/timestamps.h"
#include "common/tests/harness/xar-fixtures.h"
#include "harness/run.h"
#include "signature/signature.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The expected output is what Apple's pkgutil on macOS 26 wrote for packages
// of the same shape; the fingerprints and dates come from the openssl tool.

namespace {

std::string read(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

// The SHA-256 of a certificate as pkgutil prints it.
std::string fingerprint(const std::string &pem) {
  const std::string out = harness::runOpenSSL({"x509", "-in", pem, "-noout",
                                               "-fingerprint", "-sha256"})
                              .out;
  std::string bytes = out.substr(out.find('=') + 1);
  std::string hex;

  for (char c : bytes) {
    if (c != ':' && c != '\n')
      hex += c;
  }

  std::string text = "           ";

  for (size_t i = 0; i < hex.size(); i += 2) {
    if (i == 44)
      text += "\n           ";

    text += hex.substr(i, 2);

    if (i < 44 || i + 2 != hex.size())
      text += ' ';
  }

  return text;
}

std::string expires(const std::string &pem) {
  const std::string out = harness::runOpenSSL({"x509", "-in", pem, "-noout",
                                               "-enddate"})
                              .out;
  // notAfter=Dec 18 22:27:55 2036 GMT
  struct tm parts;
  memset(&parts, 0, sizeof(parts));
  REQUIRE(strptime(out.c_str() + out.find('=') + 1, "%b %d %H:%M:%S %Y",
                   &parts));
  char buffer[64];
  strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S +0000", &parts);
  return buffer;
}

std::string certificateBlock(const std::string &pem, const std::string &name,
                             int index, bool last) {
  std::string text = "    " + std::to_string(index) + ". " + name + "\n" +
                     "       Expires: " + expires(pem) + "\n" +
                     "       SHA256 Fingerprint:\n" + fingerprint(pem) + "\n";

  if (!last)
    text += "       " + std::string(72, '-') + "\n";

  return text;
}

x509::Identity readIdentity(const std::string &path) {
  std::string error;
  x509::KeyFile contents;
  REQUIRE(x509::readKeyFile(util::toBytes(read(path)), "", contents, error) ==
          x509::PKCS12_OK);
  const std::vector<x509::Identity> identities =
      x509::buildIdentities(contents);
  REQUIRE(identities.size() == 1);
  return identities.front();
}

struct Setup {
  Setup() {
    pki = harness::makeApplePKI();
    roots = ut::tmpDir() + "/roots.pem";
    REQUIRE(ut::writeFile(roots, read(pki + "/root.pem")));
  }

  // The package signed by the identity of the PKI 'kind' ("developer-id-
  // installer"), without a time-stamp. The certificates are from now on
  // valid.
  std::string sign(const std::string &kind, const std::string &name,
                   int64_t signingTime = time(nullptr)) {
    const x509::Identity identity =
        readIdentity(pki + "/" + kind + "-identity.pem");
    const std::string input = harness::makeUnsignedPackage();
    const util::Bytes data = util::toBytes(input);
    archive::MemorySource source(data);
    archive::XarSignSettings settings;
    settings.identity = &identity;
    settings.signingTime = signingTime;
    compress::MemorySink sink;
    std::string error;
    REQUIRE(archive::signXar(source, settings, sink, error));
    const std::string path = ut::tmpDir() + "/" + name;
    REQUIRE(ut::writeFile(path, util::toString(sink.bytes)));
    return path;
  }

  harness::Result check(const std::string &path, bool trusted) {
    if (trusted)
      setenv("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS", roots.c_str(), 1);
    else
      unsetenv("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS");

    return harness::runTool({"--check-signature", path});
  }

  std::string pki, roots;
};

} // unnamed namespace

TEST("a package without a signature") {
  const std::string path = ut::tmpDir() + "/plain.pkg";
  REQUIRE(ut::writeFile(path, harness::makeUnsignedPackage()));
  const harness::Result result =
      harness::runTool({"--check-signature", path});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "Package \"plain.pkg\":\n   Status: no signature\n");
  CHECK_EQ(result.err, "");
}

TEST("files that are not packages") {
  harness::Result result = harness::runTool({"--check-signature", "nonexist"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "Package does not exist: nonexist\n");
  CHECK_EQ(result.out, "");

  const std::string junk = ut::tmpDir() + "/junk.pkg";
  REQUIRE(ut::writeFile(junk, "junk"));
  result = harness::runTool({"--check-signature", junk});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "Could not open package: " + junk + "\n");
  CHECK_EQ(result.out, "");
}

TEST("a signature that a root of the system trusts") {
  Setup setup;
  const std::string path = setup.sign("developer-id-installer", "a.pkg");
  const harness::Result result = setup.check(path, true);
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out,
           "Package \"a.pkg\":\n"
           "   Status: signed by a certificate trusted on this system\n"
           "   Certificate Chain:\n" +
               certificateBlock(setup.pki + "/developer-id-installer.pem",
                                "Developer ID Installer: Test Org "
                                "(TEAM123456)",
                                1, false) +
               certificateBlock(setup.pki + "/devidca.pem",
                                "Test Developer ID CA", 2, false) +
               certificateBlock(setup.pki + "/root.pem", "Test Root CA", 3,
                                true) +
               "\n");
}

TEST("the line of the notary service needs a ticket for the package") {
  Setup setup;
  const std::string path = setup.sign("developer-id-installer", "n.pkg");
  const std::string untrusted = setup.sign("mac-installer", "u.pkg");
  const harness::TicketAuthority authority = harness::makeTicketAuthority();
  const harness::TicketAuthority other = harness::makeTicketAuthority("other");
  const auto getDigest = [](const std::string &package) {
    const util::Bytes data = util::toBytes(read(package));
    archive::MemorySource source(data);
    archive::XarReader reader;
    std::string error;
    REQUIRE(reader.open(source, error));
    return reader.tocDigest();
  };
  const auto staple = [](const std::string &package, const std::string &name,
                         const util::Bytes &ticket) {
    const std::string stapled = ut::tmpDir() + "/" + name;
    REQUIRE(ut::writeFile(
        stapled,
        read(package) + util::toString(harness::makeXarTrailer(ticket))));
    return stapled;
  };
  const auto makeTicket = [&](const util::Bytes &digest) {
    return harness::signTicket(
        authority, harness::makeTicketPayload({{1, digest}}, time(nullptr)));
  };
  const util::Bytes ticket = makeTicket(getDigest(path));
  util::Bytes changed = ticket;
  changed[changed.size() - 1] ^= 1;

  const struct {
    const char *name;
    std::string path;
    util::Bytes root;
    bool notarized;
  } cases[] = {
      {"stapled", staple(path, "a.pkg", ticket), authority.rootDER, true},
      {"no ticket", path, authority.rootDER, false},
      {"another root", staple(path, "b.pkg", ticket), other.rootDER, false},
      {"changed", staple(path, "c.pkg", changed), authority.rootDER, false},
      {"another package",
       staple(path, "d.pkg", makeTicket(util::Bytes(20, 7))),
       authority.rootDER, false},
      {"no ticket inside", staple(path, "e.pkg", util::Bytes(30, 7)),
       authority.rootDER, false},
  };
  setenv("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS", setup.roots.c_str(), 1);

  for (const auto &entry : cases) {
    ut::Context context(entry.name);
    std::ostringstream out, err;
    CHECK_EQ(signature::checkSignature(entry.path, out, err, {entry.root}), 0);
    CHECK_CONTAINS(
        out.str(),
        std::string(
            "   Status: signed by a certificate trusted on this system\n") +
            (entry.notarized
                 ? "   Notarization: trusted by the Apple notary service\n"
                 : "") +
            "   Certificate Chain:\n");
  }

  // The program accepts only Apple's roots for tickets, whatever the
  // variable names.
  ut::writeFile(setup.roots, read(setup.roots) + read(authority.root));
  harness::Result result = setup.check(cases[0].path, true);
  CHECK_EQ(result.status, 0);
  CHECK(!ut::contains(result.out, "Notarization"));

  // The signer of the package comes first.
  unsetenv("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS");
  std::ostringstream out, err;
  CHECK_EQ(signature::checkSignature(
               staple(untrusted, "f.pkg", makeTicket(getDigest(untrusted))),
               out, err, {authority.rootDER}),
           1);
  CHECK(!ut::contains(out.str(), "Notarization"));
}

TEST("a signature of a root that is not trusted") {
  Setup setup;
  const std::string path = setup.sign("mac-installer", "b.pkg");
  const harness::Result result = setup.check(path, false);
  CHECK_EQ(result.status, 1);
  CHECK(util::startsWith(result.out,
                         "Package \"b.pkg\":\n"
                         "   Status: signed by untrusted certificate\n"));
  CHECK_CONTAINS(result.out, "    1. 3rd Party Mac Developer Installer: ");
  CHECK_CONTAINS(result.out, "    3. Test Root CA\n");
}

TEST("a file of trusted roots that cannot be used is an error") {
  const std::string path = ut::tmpDir() + "/roots-plain.pkg";
  REQUIRE(ut::writeFile(path, harness::makeUnsignedPackage()));
  const std::string missing = ut::tmpDir() + "/no-roots.pem";
  const std::string dir = ut::tmpDir() + "/roots-dir";
  REQUIRE(ut::makeDirs(dir));
  const std::string junk = ut::tmpDir() + "/junk.pem";
  REQUIRE(ut::writeFile(junk, "junk"));
  const std::string broken = ut::tmpDir() + "/broken.pem";
  REQUIRE(ut::writeFile(broken, "-----BEGIN CERTIFICATE-----\nAAAA\n"
                                "-----END CERTIFICATE-----\n"));
  const std::string other = ut::tmpDir() + "/other.pem";
  REQUIRE(ut::writeFile(other, "-----BEGIN OTHER-----\nAAAA\n"
                               "-----END OTHER-----\n"));

  const auto check = [&path](const std::string &roots) {
    setenv("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS", roots.c_str(), 1);
    return harness::runTool({"--check-signature", path});
  };
  const auto prefix = [](const std::string &roots) {
    return "pkgutil: OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS: " + roots + ": ";
  };

  harness::Result result = check(missing);
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, prefix(missing) + strerror(ENOENT) + "\n");
  result = check(dir);
  CHECK_EQ(result.err, prefix(dir) + strerror(EISDIR) + "\n");

  for (const std::string &roots : {junk, broken}) {
    result = check(roots);
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.out, "");
    REQUIRE(util::startsWith(result.err, prefix(roots)));
    // A reason follows the name of the file.
    CHECK(result.err.size() > prefix(roots).size() + 1);
  }

  result = check(other);
  CHECK_EQ(result.err, prefix(other) + "no certificate in the file\n");

  result = check("");
  CHECK_EQ(result.out,
           "Package \"roots-plain.pkg\":\n   Status: no signature\n");
  CHECK_EQ(result.err, "");
  unsetenv("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS");
}

TEST("damaged signatures and members") {
  Setup setup;
  const std::string path = setup.sign("developer-id-installer", "c.pkg");
  const std::string good = read(path);
  // The heap starts after the 28 byte header and the table of contents; the
  // CMS signature is at 276 in it, the last bytes are the data of a member.
  uint64_t tableSize = 0;

  for (int i = 0; i < 8; ++i)
    tableSize = tableSize << 8 | static_cast<unsigned char>(good[8 + i]);

  const size_t heap = 28 + static_cast<size_t>(tableSize);
  // A byte of the RSA signature at the end of the SignerInfo, before the
  // zeros that fill the CMS slot.
  size_t last = heap + 276 + 6144 - 1;

  while (good[last] == 0)
    --last;

  std::string bad = good;
  bad[last - 20] ^= 1;
  REQUIRE(ut::writeFile(path, bad));
  harness::Result result = setup.check(path, true);
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "Package \"c.pkg\":\n   Status: invalid signature\n");

  bad = good;
  bad[bad.size() - 3] ^= 1;
  REQUIRE(ut::writeFile(path, bad));
  result = setup.check(path, true);
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "Package \"c.pkg\":\n   Status: package is invalid "
                       "(checksum did not verify)\n");
}

TEST("a package with a CMS signature and no RSA signature") {
  Setup setup;
  const x509::Identity identity =
      readIdentity(setup.pki + "/developer-id-installer-identity.pem");
  const std::string tsa = harness::makeAppleTSA("tsa", "apple-pki/root");
  const std::string path = ut::tmpDir() + "/d.pkg";
  const cms::Timestamper stamp = [&](const util::Bytes &signature,
                                     util::Bytes &token, std::string &) {
    token = harness::makeTimestampToken(tsa, signature, "sha1");
    return true;
  };
  const auto make = [&](const cms::Timestamper &timestamper,
                        int64_t signingTime = 1700000000) {
    return harness::makeCmsPackage([&](const std::string &digest) {
      util::Bytes der;
      std::string error;
      REQUIRE(cms::signPackage(identity, util::toBytes(digest), signingTime,
                               der, error, timestamper));
      return util::toString(der);
    });
  };
  const std::string good = make(stamp);
  REQUIRE(ut::writeFile(path, good));
  harness::Result result = setup.check(path, true);
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out,
                 "   Status: signed by a certificate trusted on this system\n"
                 "   Signed with a trusted timestamp on: ");
  CHECK_CONTAINS(result.out,
                 "   Certificate Chain:\n" +
                     certificateBlock(
                         setup.pki + "/developer-id-installer.pem",
                         "Developer ID Installer: Test Org (TEAM123456)", 1,
                         false));

  // Neither the signer nor the authority chains to a trusted root; an
  // untrusted time-stamp makes the signature invalid, as with Apple's tool.
  result = setup.check(path, false);
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "Package \"d.pkg\":\n   Status: invalid signature\n");

  std::string bad = good;
  bad[bad.size() - 3] ^= 1;
  REQUIRE(ut::writeFile(path, bad));
  result = setup.check(path, true);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "Status: package is invalid (checksum did not "
                             "verify)\n");

  // An untrusted signer still shows the time of a trusted time-stamp.
  harness::makeApplePKI("tsa-pki");
  const std::string otherTsa = harness::makeAppleTSA("tsa2", "tsa-pki/root");
  const std::string signerRoots = setup.roots;
  setup.roots = ut::tmpDir() + "/tsa-pki/root.pem";
  const cms::Timestamper otherStamp = [&](const util::Bytes &signature,
                                          util::Bytes &token, std::string &) {
    token = harness::makeTimestampToken(otherTsa, signature, "sha1");
    return true;
  };
  REQUIRE(ut::writeFile(path, make(otherStamp)));
  result = setup.check(path, true);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out,
                 "   Status: signed by untrusted certificate\n"
                 "   Signed with a trusted timestamp on: ");
  setup.roots = signerRoots;

  // Without a time-stamp the certificates must be valid now and at the
  // signing time.
  const std::string plain = make(cms::Timestamper(), time(nullptr));
  REQUIRE(ut::writeFile(path, plain));
  result = setup.check(path, true);
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out,
                 "   Status: signed by a certificate trusted on this system\n"
                 "   Certificate Chain:\n"
                 "    1. Developer ID Installer: Test Org");
  result = setup.check(path, false);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "   Status: signed by untrusted certificate\n");
  REQUIRE(ut::writeFile(path, make(cms::Timestamper())));
  result = setup.check(path, true);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "   Status: signed by untrusted certificate\n");
  CHECK_CONTAINS(result.out, "    1. Developer ID Installer: Test Org");
}

TEST("a time-stamp of another service that is trusted") {
  Setup setup;
  const x509::Identity identity =
      readIdentity(setup.pki + "/developer-id-installer-identity.pem");
  harness::makeCertificate("svc-root", "",
                           "basicConstraints=critical,CA:TRUE\n"
                           "keyUsage=critical,keyCertSign,cRLSign\n");
  const std::string tsa = harness::makeAppleTSA(
      "svc", "svc-root", "extendedKeyUsage=timeStamping\n");
  const std::string path = ut::tmpDir() + "/s.pkg";
  REQUIRE(ut::writeFile(
      path, harness::makeCmsPackage([&](const std::string &digest) {
        util::Bytes der;
        std::string error;
        REQUIRE(cms::signPackage(
            identity, util::toBytes(digest), 1700000000, der, error,
            [&](const util::Bytes &signature, util::Bytes &token,
                std::string &) {
              token = harness::makeTimestampToken(tsa, signature, "sha1");
              return true;
            }));
        return util::toString(der);
      })));
  archive::XarTimestampService service;
  service.anchors.push_back(
      util::toBytes(read(ut::tmpDir() + "/svc-root.der")));
  service.policy.extendedKeyUsage = "1.3.6.1.5.5.7.3.8";
  service.policy.intermediatesNeedPurpose = true;
  setenv("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS", setup.roots.c_str(), 1);
  std::ostringstream out, err;
  CHECK_EQ(signature::checkSignature(path, out, err, {}, {service}), 0);
  CHECK_CONTAINS(out.str(),
                 "   Status: signed by a certificate trusted on this system\n"
                 "   Signed with a trusted timestamp on: ");

  // The program does not trust the service of the test.
  const harness::Result result = setup.check(path, true);
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "Package \"s.pkg\":\n   Status: invalid signature\n");

  // The root of a service is none for a signer.
  unsetenv("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS");
  const std::string signerRoot = ut::tmpDir() + "/signer-root.der";
  harness::runOpenSSL({"x509", "-in", setup.pki + "/root.pem", "-outform",
                       "DER", "-out", signerRoot});
  service.anchors.push_back(util::toBytes(read(signerRoot)));
  std::ostringstream untrusted;
  CHECK_EQ(
      signature::checkSignature(path, untrusted, err, {}, {service}), 1);
  CHECK_CONTAINS(untrusted.str(),
                 "   Status: signed by untrusted certificate\n");
}

TEST("an expired certificate without a time-stamp") {
  Setup setup;
  const std::string expired =
      "Package \"e.pkg\":\n"
      "   Status: signed by a certificate that has since expired\n"
      "   Certificate Chain:\n"
      "    1. Developer ID Installer: Test Org (TEAM123456)\n";
  // The certificates are valid for ten years.
  const int64_t later = time(nullptr) + 11 * 365 * int64_t(86400);
  std::string path =
      setup.sign("developer-id-installer", "e.pkg", later);
  harness::Result result = setup.check(path, true);
  CHECK_EQ(result.status, 1);
  CHECK(util::startsWith(result.out, expired));
  CHECK_CONTAINS(result.out, "    3. Test Root CA\n");

  // Under a root that is not trusted it is not only expired.
  result = setup.check(path, false);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "   Status: signed by untrusted certificate\n");
}

TEST("a certificate that is not valid now has no line \"Expires\"") {
  if (!harness::isOpenSSL3() ||
      harness::runOpenSSL({"x509", "-help"}).err.find("-not_before") ==
          std::string::npos)
    SKIP("openssl x509 has no -not_before");

  harness::makeCertificate("root", "", "basicConstraints=critical,CA:TRUE\n");
  const std::string path = ut::tmpDir() + "/f.pkg";

  for (bool past : {true, false}) {
    ut::Context context(past ? "expired" : "not valid yet");
    harness::makeCertificate(
        "signer", "root", "basicConstraints=critical,CA:FALSE\n", "3650",
        {"-not_before", past ? "20200101000000Z" : "20500101000000Z",
         "-not_after", past ? "20210101000000Z" : "20510101000000Z"});
    const std::string d = ut::tmpDir() + "/";
    REQUIRE(ut::writeFile(d + "id.pem", read(d + "signer.key") +
                                            read(d + "signer.pem") +
                                            read(d + "root.pem")));
    const x509::Identity identity = readIdentity(d + "id.pem");
    REQUIRE(ut::writeFile(
        path, harness::makeCmsPackage([&](const std::string &digest) {
          util::Bytes der;
          std::string error;
          REQUIRE(cms::signPackage(identity, util::toBytes(digest),
                                   1700000000, der, error));
          return util::toString(der);
        })));
    const harness::Result result =
        harness::runTool({"--check-signature", path});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "    1. Test signer\n"
                               "       SHA256 Fingerprint:\n");
    CHECK_CONTAINS(result.out, "    2. Test root\n       Expires: ");
  }
}

TEST("the usage, abbreviations and the receipt commands") {
  harness::Result result = harness::runTool({});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "");
  CHECK_CONTAINS(result.err, "Usage: pkgutil [OPTIONS] [COMMANDS] ...\n\n"
                             "Options:\n  --help ");
  CHECK_CONTAINS(result.err, "  --check-signature PATH Validate the "
                             "signature of the pkg at PATH and print "
                             "certificate information\n\n");

  CHECK_CONTAINS(result.err,
                 "  --expand PKG DIR       Expand the flat package PKG to "
                 "DIR\n"
                 "  --expand-full PKG DIR  Expand the flat package PKG to "
                 "DIR, including Payloads\n");

  const std::string usage = result.err;

  for (const std::vector<std::string> &args :
       {std::vector<std::string>{"--help"}, {"-h"}, {"--he"}, {"-v", "-h"},
        {"--help", "--bogus"}, {"--pkgs", "--help"}}) {
    result = harness::runTool(args);
    CHECK_EQ(result.status, 0);
    CHECK_EQ(result.out, "");
    CHECK_EQ(result.err, usage);
  }

  for (const std::vector<std::string> &args :
       {std::vector<std::string>{"--verbose"}, {"--bogus", "--help"},
        {"--help=x"}, {"-x", "-h"}}) {
    CHECK_EQ(harness::runTool(args).status, 1);
  }

  result = harness::runTool({"--version", "--bogus"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "OSXCross pkgutil unknown commit (built unknown)\n");
  CHECK_EQ(result.err, "");
  result = harness::runTool({"--version=1"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "`--version' doesn't allow an argument");
  // --ver stays --verbose, --vers stays unknown.
  CHECK_EQ(harness::runTool({"--ver"}).status, 1);
  CHECK_EQ(harness::runTool({"--ver"}).err, usage);
  CHECK_CONTAINS(harness::runTool({"--vers"}).err,
                 "unrecognized option `--vers'");

  result = harness::runTool({"--bogus"});
  CHECK_EQ(result.status, 1);
  CHECK(util::startsWith(result.err,
                         "pkgutil: unrecognized option `--bogus'\nUsage"));
  result = harness::runTool({"--check-signature"});
  CHECK_CONTAINS(result.err, "pkgutil: option `--check-signature' requires "
                             "an argument\nUsage:");
  // One operand of two is missing.
  for (const std::vector<std::string> &args :
       {std::vector<std::string>{"--expand", "x.pkg"},
        {"--expand-full", "x.pkg"}, {"--flatten", "dir"}, {"--expand=x.pkg"}}) {
    result = harness::runTool(args);
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "requires an argument\nUsage:");
  }

  result = harness::runTool({"--check-sig", "nonexist"});
  CHECK_EQ(result.err, "Package does not exist: nonexist\n");
  result = harness::runTool({"--p", "x"});
  CHECK_CONTAINS(result.err, "pkgutil: option `--p' is ambiguous");

  result = harness::runTool({"--pkgs"});
  CHECK_EQ(result.status, 2);
  CHECK_CONTAINS(result.err, "receipt database");
}

// As measured with Apple's pkgutil on macOS 27, except that there a command
// after --expand or --flatten is taken for the destination and does not run.
TEST("several commands all run, in order, and a failure stays") {
  const std::string path = ut::tmpDir() + "/several.pkg";
  REQUIRE(ut::writeFile(path, harness::makeUnsignedPackage()));
  const std::string report =
      "Package \"several.pkg\":\n   Status: no signature\n";
  const std::string missing = "Package does not exist: nonexist\n";

  // The unsigned package fails the check, whatever comes after it.
  harness::Result result = harness::runTool(
      {"--check-signature", path, "--payload-files", path});
  CHECK_EQ(result.status, 1);
  CHECK(util::startsWith(result.out, report + "\n"));

  result = harness::runTool(
      {"--check-signature", "nonexist", "--check-signature", path});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, missing);
  CHECK_EQ(result.out, "\n" + report);

  result = harness::runTool(
      {"--check-signature", path, "--check-signature", "nonexist"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, report + "\n");
  CHECK_EQ(result.err, missing);

  result = harness::runTool(
      {"--check-signature", "nonexist", "--check-signature", "nonexist"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, missing + missing);

  // A command after one with two operands runs, too.
  const std::string dir = ut::tmpDir() + "/several.d";
  ut::removeAll(dir);
  result = harness::runTool(
      {"--expand", path, dir, "--check-signature", "nonexist"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, missing);
  CHECK(ut::pathExists(dir));

  result = harness::runTool({"--pkgs", "--check-signature", "nonexist"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "receipt database");
  CHECK_CONTAINS(result.err, missing);

  // Nothing runs if the command line is wrong.
  result = harness::runTool({"--check-signature", path, "--bogus"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "");
}
