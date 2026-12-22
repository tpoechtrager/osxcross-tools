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

#include "common/formats/archive/apple-roots.h"

#include <sstream>

#include "common/crypto/crypto.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/xar-signature.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The certificates are compared with the manifest, not with copies: the
// repository holds no Apple certificate.

namespace {

struct ManifestEntry {
  std::string fileName, url, sha256, checked;
};

std::vector<ManifestEntry> readManifest() {
  std::string text;
  REQUIRE(ut::readFile(std::string(UT_COMMON_DIR) +
                           "/formats/third_party/apple-roots/manifest.txt",
                       text));
  std::vector<ManifestEntry> entries;
  std::istringstream lines(text);
  std::string line;

  while (std::getline(lines, line)) {
    if (line.empty() || line[0] == '#')
      continue;

    std::istringstream fields(line);
    ManifestEntry entry;
    REQUIRE(std::getline(fields, entry.fileName, '\t'));
    REQUIRE(std::getline(fields, entry.url, '\t'));
    REQUIRE(std::getline(fields, entry.sha256, '\t'));
    REQUIRE(std::getline(fields, entry.checked, '\t'));
    entries.push_back(entry);
  }

  return entries;
}

} // unnamed namespace

TEST("the built-in Apple roots are those of the manifest") {
  const std::vector<ManifestEntry> manifest = readManifest();
  const std::vector<archive::AppleRootCertificate> roots =
      archive::getAppleRootCertificates();

  REQUIRE(!manifest.empty());
  REQUIRE(roots.size() == manifest.size());

  for (size_t i = 0; i < roots.size(); ++i) {
    CHECK_EQ(roots[i].fileName, manifest[i].fileName);
    CHECK_EQ(util::toHex(crypto::hash(crypto::SHA256, roots[i].der)),
             manifest[i].sha256);

    // Each is a self-signed CA certificate.
    x509::Certificate certificate;
    std::string error;
    REQUIRE(x509::parseCertificate(roots[i].der, certificate, error));
    CHECK(certificate.isCA);
    CHECK(certificate.subjectName == certificate.issuer);
    CHECK(x509::isSignedBy(certificate, certificate, error));
  }
}

TEST("the AEA root is not an anchor for software updates") {
  const archive::XarTrust trust = archive::getAppleSoftwareUpdateTrust(0);
  REQUIRE(trust.anchors.size() == 1);
  CHECK_EQ(util::toHex(crypto::hash(crypto::SHA256, trust.anchors[0])),
           "b0b1730ecbc7ff4505142c49f1295e6eda6bcaed7e2c68c5be91b5a11001f024");
}
