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

namespace {

const char Directory[] = UT_COMMON_DIR "/formats/third_party/apple-roots/";

std::vector<std::string> readFileNames(const std::string &list) {
  std::string text;
  REQUIRE(ut::readFile(Directory + list, text));
  std::vector<std::string> names;
  std::istringstream lines(text);
  std::string line;

  while (std::getline(lines, line)) {
    if (!line.empty() && line[0] != '#')
      names.push_back(line.substr(0, line.find('\t')));
  }

  return names;
}

} // unnamed namespace

TEST("the built-in Apple roots are the files of roots.txt") {
  const std::vector<std::string> names = readFileNames("roots.txt");
  const std::vector<archive::AppleRootCertificate> roots =
      archive::getAppleRootCertificates();

  REQUIRE(!names.empty());
  REQUIRE(roots.size() == names.size());

  for (size_t i = 0; i < roots.size(); ++i) {
    std::string file;
    REQUIRE(ut::readFile(Directory + names[i], file));
    CHECK_EQ(roots[i].fileName, names[i]);
    CHECK(roots[i].der == util::toBytes(file));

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
