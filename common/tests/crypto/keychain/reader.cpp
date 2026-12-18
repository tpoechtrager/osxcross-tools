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

#include "common/crypto/keychain/reader.h"

#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string contentOf(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

std::string write(const std::string &path, const std::string &content) {
  REQUIRE(ut::makeDirs(path.substr(0, path.rfind('/'))));
  REQUIRE(ut::writeFile(path, content));
  return path;
}

std::string commonName(const keychain::Entry &entry) {
  return entry.identity.chain.front().commonName;
}

} // unnamed namespace

TEST("a record for each file with its keychain, path and data") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string dir = ut::tmpDir() + "/keys";
  const std::string a = write(dir + "/a.pem", contentOf(pki.identityPEM));
  const std::string b = write(dir + "/b.pem", contentOf(pki.rootPEM));
  keychain::Reader reader({dir, "unused"});
  CHECK(reader.files().empty());
  CHECK(reader.addFile(0, a).ok());
  CHECK(reader.addFile(0, b).ok());

  REQUIRE(reader.files().size() == 2u);
  CHECK_EQ(reader.files()[0].path, a);
  CHECK_EQ(reader.files()[0].keychain, 0u);
  CHECK_EQ(reader.files()[0].data.size(), contentOf(a).size());
  CHECK(!reader.files()[0].locked);
  CHECK_EQ(reader.files()[0].contents.keys.size(), 1u);
  CHECK_EQ(reader.files()[0].contents.certificates.size(), 3u);
  CHECK_EQ(reader.files()[1].path, b);
  CHECK_EQ(reader.files()[1].contents.keys.size(), 0u);
  CHECK_EQ(reader.files()[1].contents.certificates.size(), 1u);
}

TEST("a file that fails gives a status and no record") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string dir = ut::tmpDir() + "/keys";
  keychain::Reader reader({dir});

  keychain::Status status = reader.addFile(0, dir + "/missing.pem");
  CHECK(!status.ok());
  CHECK(status.code == keychain::Status::UNREADABLE);
  CHECK_EQ(status.path, dir + "/missing.pem");
  CHECK_EQ(status.message, "cannot read the file");

  const std::string bad = write(dir + "/bad.pem",
                                "-----BEGIN CERTIFICATE-----\nAAAA\n"
                                "-----END CERTIFICATE-----\n");
  status = reader.addFile(0, bad);
  CHECK(status.code == keychain::Status::INVALID);
  CHECK_EQ(status.path, bad);
  CHECK_EQ(status.message, "invalid certificate");

  const std::string text = write(dir + "/text.pem", "no key here\n");
  status = reader.addFile(0, text);
  CHECK(status.code == keychain::Status::INVALID);
  CHECK_EQ(status.message, "not a PKCS#12 file");
  CHECK(reader.files().empty());
  CHECK(reader.getIdentities().empty());
}

TEST("an index out of range is an error and changes nothing") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string dir = ut::tmpDir() + "/keys";
  const std::string a = write(dir + "/a.pem", contentOf(pki.identityPEM));
  keychain::Reader reader({dir});

  // The file exists, so that only the index is wrong.
  keychain::Status status = reader.addFile(1, a);
  CHECK(status.code == keychain::Status::BAD_INDEX);
  CHECK_EQ(status.path, a);
  CHECK_EQ(status.message, "no such keychain");
  CHECK(reader.files().empty());

  status = reader.unlock(0, "x");
  CHECK(status.code == keychain::Status::BAD_INDEX);
  CHECK_EQ(status.message, "no such file");

  REQUIRE(reader.addFile(0, a).ok());
  CHECK(reader.unlock(1, "x").code == keychain::Status::BAD_INDEX);
  CHECK(reader.unlock(0, "x").ok());
  CHECK_EQ(reader.getIdentities().size(), 1u);
}

TEST("a file with a password gives no identity until it is unlocked") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  keychain::Reader reader({pki.identityP12});
  CHECK(reader.addFile(0, pki.identityP12).ok());
  REQUIRE(reader.files().size() == 1u);
  CHECK(reader.files()[0].locked);
  CHECK(reader.files()[0].contents.keys.empty());
  CHECK(reader.files()[0].contents.certificates.empty());
  CHECK_EQ(reader.files()[0].data.size(), contentOf(pki.identityP12).size());
  CHECK(reader.getIdentities().empty());

  // A wrong password leaves the file locked, and it can be tried again.
  keychain::Status status = reader.unlock(0, "wrong");
  CHECK(status.code == keychain::Status::WRONG_PASSWORD);
  CHECK_EQ(status.path, pki.identityP12);
  CHECK_CONTAINS(status.message, "wrong password");
  CHECK(reader.files()[0].locked);
  CHECK(reader.getIdentities().empty());

  CHECK(reader.unlock(0, "secret").ok());
  CHECK(!reader.files()[0].locked);
  CHECK_EQ(reader.files()[0].contents.keys.size(), 1u);
  const std::vector<keychain::Entry> entries = reader.getIdentities();
  REQUIRE(entries.size() == 1u);
  CHECK_EQ(entries[0].keychain, pki.identityP12);
  CHECK_EQ(entries[0].identity.chain.size(), 3u);

  // An open file stays as it is.
  CHECK(reader.unlock(0, "anything").ok());
  CHECK_EQ(reader.getIdentities().size(), 1u);
}

TEST("a key and its certificate in separate files of one keychain") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string dir = ut::tmpDir() + "/keychain";
  keychain::Reader reader({dir});
  CHECK(reader.addFile(0, write(dir + "/1-key.pem",
                                contentOf(pki.leafKey))).ok());
  CHECK(reader.getIdentities().empty());
  CHECK(reader.addFile(0, write(dir + "/2-leaf.pem",
                                contentOf(pki.leafPEM))).ok());
  CHECK(reader.addFile(0, write(dir + "/3-chain.pem",
                                contentOf(pki.dir + "/chain.pem"))).ok());

  // The identity reports the keychain that was given, not the file.
  const std::vector<keychain::Entry> entries = reader.getIdentities();
  REQUIRE(entries.size() == 1u);
  CHECK_EQ(entries[0].keychain, dir);
  CHECK_EQ(entries[0].identity.chain.size(), 3u);
}

TEST("the chain of an identity uses the certificates of other keychains") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string a = write(ut::tmpDir() + "/a/id.pem",
                              contentOf(pki.leafKey) +
                                  contentOf(pki.leafPEM));
  const std::string b = write(ut::tmpDir() + "/b/chain.pem",
                              contentOf(pki.dir + "/chain.pem"));
  keychain::Reader reader({ut::tmpDir() + "/a", ut::tmpDir() + "/b"});
  CHECK(reader.addFile(0, a).ok());
  CHECK_EQ(reader.getIdentities()[0].identity.chain.size(), 1u);
  CHECK(reader.addFile(1, b).ok());

  const std::vector<keychain::Entry> entries = reader.getIdentities();
  REQUIRE(entries.size() == 1u);
  CHECK_EQ(entries[0].keychain, ut::tmpDir() + "/a");
  CHECK_EQ(entries[0].identity.chain.size(), 3u);
}

TEST("an identity in two keychains stays with the first one") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string other = harness::makeLeaf(pki, "second", {"-days", "30"});
  const std::string a = write(ut::tmpDir() + "/a/id.pem",
                              contentOf(pki.identityPEM));
  const std::string b = write(ut::tmpDir() + "/b/id.pem",
                              contentOf(pki.identityPEM));
  const std::string c = write(ut::tmpDir() + "/b/other.pem",
                              contentOf(other + ".key") +
                                  contentOf(other + ".pem"));

  // The keychain that is listed first has the identity that both have.
  for (int order = 0; order < 2; ++order) {
    ut::Context context(order ? "b listed first" : "a listed first");
    const std::string first = ut::tmpDir() + (order ? "/b" : "/a");
    const std::string second = ut::tmpDir() + (order ? "/a" : "/b");
    keychain::Reader reader({first, second});
    CHECK(reader.addFile(0, order ? b : a).ok());
    CHECK(reader.addFile(1, order ? a : b).ok());
    CHECK(reader.addFile(order ? 0 : 1, c).ok());

    const std::vector<keychain::Entry> entries = reader.getIdentities();
    REQUIRE(entries.size() == 2u);
    CHECK_EQ(entries[0].keychain, first);
    CHECK_EQ(entries[1].keychain, ut::tmpDir() + "/b");
    CHECK(entries[0].identity.chain.front().der !=
          entries[1].identity.chain.front().der);
  }

  // The same keychain given twice is read twice, and its identities are
  // one.
  keychain::Reader twice({ut::tmpDir() + "/a", ut::tmpDir() + "/a"});
  CHECK(twice.addFile(0, a).ok());
  CHECK(twice.addFile(1, a).ok());
  CHECK_EQ(twice.getIdentities().size(), 1u);
}

TEST("identities of unlocked files come after those of open files") {
  // "Late": the key is in an open file (b.pem), its certificate in a
  // PKCS#12 file that needs a password (c.p12). "Early" and "Other": key and
  // certificate in a PKCS#12 file with a password each (a.p12, d.p12).
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string dir = ut::tmpDir() + "/keychain";
  REQUIRE(ut::makeDirs(dir));
  const char *const names[] = {"Early", "Late", "Other"};
  std::string leaves[3];

  for (int i = 0; i < 3; ++i) {
    leaves[i] = harness::makeLeaf(pki, names[i], {"-days", "30"},
                                  std::string("Developer ID Application: ") +
                                      names[i]);
  }

  harness::writePKCS12(pki, leaves[0] + ".key", leaves[0] + ".pem",
                       dir + "/a.p12", "secret");
  write(dir + "/b.pem", contentOf(leaves[1] + ".key"));
  harness::runOpenSSL({"pkcs12", "-export", "-nokeys", "-in",
                       leaves[1] + ".pem", "-certfile",
                       pki.dir + "/chain.pem", "-out", dir + "/c.p12",
                       "-passout", "pass:secret"});
  harness::writePKCS12(pki, leaves[2] + ".key", leaves[2] + ".pem",
                       dir + "/d.p12", "secret");

  keychain::Reader reader({dir});
  CHECK(reader.addFile(0, dir + "/a.p12").ok());
  CHECK(reader.addFile(0, dir + "/b.pem").ok());
  CHECK(reader.addFile(0, dir + "/c.p12").ok());
  CHECK(reader.addFile(0, dir + "/d.p12").ok());
  CHECK(reader.getIdentities().empty());

  // The key of b.pem comes first, whatever the names of the files. Then
  // come the files in the order in which they were unlocked: d.p12, a.p12.
  CHECK(reader.unlock(3, "secret").ok());
  CHECK(reader.unlock(2, "secret").ok());
  CHECK(reader.unlock(0, "secret").ok());
  const std::vector<keychain::Entry> entries = reader.getIdentities();
  REQUIRE(entries.size() == 3u);
  CHECK_EQ(commonName(entries[0]), "Developer ID Application: Late");
  CHECK_EQ(commonName(entries[1]), "Developer ID Application: Other");
  CHECK_EQ(commonName(entries[2]), "Developer ID Application: Early");
  CHECK_EQ(entries[0].keychain, dir);
}
