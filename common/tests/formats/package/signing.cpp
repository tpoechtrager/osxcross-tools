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

#include "common/formats/package/signing.h"

#include "common/tests/harness/certificates.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A keychain with the installer identity of a test PKI, and one of another
// kind.
package::SigningRequest makeRequest(const std::string &name) {
  const std::string pki = harness::makeApplePKI();
  const std::string keychain = ut::tmpDir() + "/signing-keychain";
  ut::removeAll(keychain);
  REQUIRE(ut::makeDirs(keychain));

  for (const char *kind : {"developer-id-installer", "developer-id"}) {
    std::string identity;
    REQUIRE(ut::readFile(pki + "/" + kind + "-identity.pem", identity));
    REQUIRE(ut::writeFile(keychain + "/" + kind + ".pem", identity));
  }

  package::SigningRequest request;
  request.identity.name = name;
  request.identity.keychains.push_back(keychain);
  request.identity.passwordVariable = "OSXCROSS_TOOLS_TEST_PASSWORD";
  request.identity.passwordFileVariable = "OSXCROSS_TOOLS_TEST_PASSWORD_FILE";
  request.timestamp = false;
  request.signingTime = 1700000000;
  return request;
}

} // unnamed namespace

TEST("an installer identity is found and signs a new archive") {
  package::InstallerSigning signing;
  std::string error;
  REQUIRE(signing.prepare(makeRequest("Installer"), error));
  CHECK(!signing.getSettings().timestamper);
  CHECK_EQ(signing.getSettings().signingTime, int64_t(1700000000));
  CHECK(!signing.getSigner().keychain.empty());

  archive::XarWriter writer;
  REQUIRE(writer.sign(signing.getSettings(), error));
  xml::Element root = archive::makeXarElement("xar");
  root.children.push_back(archive::makeXarElement("toc"));
  REQUIRE(writer.prepare(root, "2023-11-14T22:13:20", error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));
  CHECK(!sink.bytes.empty());
}

TEST("only installer identities sign installers") {
  package::InstallerSigning signing;
  std::string error;
  package::SigningRequest request = makeRequest("Nobody");
  CHECK(!signing.prepare(request, error));
  CHECK_EQ(error, "Could not find appropriate signing identity for "
                  "\xe2\x80\x9cNobody\xe2\x80\x9d in keychain at \xe2\x80\x9c" +
                      request.identity.keychains[0] + "\xe2\x80\x9d.");
  // The application identity is not one for installers.
  CHECK(!signing.prepare(makeRequest("Developer ID Application"), error));
}

TEST("a time-stamp URL that is not HTTP is refused") {
  package::InstallerSigning signing;
  std::string error;
  package::SigningRequest request = makeRequest("Installer");
  request.timestamp = true;
  request.timestampURL = "ftp://example.com/";
  CHECK(!signing.prepare(request, error));
  CHECK_EQ(error, "only HTTP timestamp URLs are supported");
  request.timestampURL = "http://127.0.0.1:1/";
  REQUIRE(signing.prepare(request, error));
  CHECK(static_cast<bool>(signing.getSettings().timestamper));
}

TEST("a request need not name the variables for a password") {
  package::InstallerSigning signing;
  std::string error;
  package::SigningRequest request = makeRequest("Installer");
  request.identity.passwordVariable = nullptr;
  request.identity.passwordFileVariable = nullptr;
  CHECK(signing.prepare(request, error));
}
