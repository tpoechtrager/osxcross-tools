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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

// What the signature of an item has to be like.

#include <algorithm>

#include "common/base/util/file.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "common/crypto/x509/x509.h"
#include "common/tests/harness/certificates.h"
#include "harness/fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// The last SuperBlob of the file; 'data.size()' if it has none.
size_t findSignature(const util::Bytes &data, size_t end) {
  for (size_t i = end; i-- > 4;) {
    if (util::readBE32(&data[i - 4]) == blob::MagicEmbeddedSignature)
      return i - 4;
  }

  return data.size();
}

// Gives the entry of the CMS signature the type of the requirements.
void duplicateEntry(util::Bytes &data, size_t offset) {
  const uint32_t count = util::readBE32(&data[offset + 8]);
  bool found = false;

  for (uint32_t i = 0; i < count; ++i) {
    uint8_t *type = &data[offset + 12 + 8 * i];

    if (util::readBE32(type) == signature::SlotSignature) {
      util::writeBE32(type, signature::SlotRequirements);
      found = true;
    }
  }

  REQUIRE(found);
}

// Signs the item with the identity of a PEM file.
void sign(const std::string &identity, const std::string &path) {
  harness::runCodesign({"-f", "-s", identity, path});
}

} // unnamed namespace

TEST("two entries of one type in the signature of an architecture") {
  const harness::Setup setup;
  const std::string app = harness::makeApp("App", "universal");
  const std::string executable = app + "/Contents/MacOS/App";
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfApp(app));
  const util::Bytes original = harness::readBytes(executable);
  const size_t last = findSignature(original, original.size());
  const size_t first = findSignature(original, last);
  REQUIRE(last < original.size() && first < original.size());

  for (const size_t offset : {first, last}) {
    ut::Context context(std::to_string(offset));
    util::Bytes data = original;
    duplicateEntry(data, offset);
    harness::writeBytes(executable, data, 0755);
    // codesign takes the first entry.
    harness::runCodesign({"--verify", app});
    const harness::Result result = setup.staple(app, ticket);
    CHECK_EQ(result.status, 66);
    CHECK_CONTAINS(result.err, "two entries of the same type");
    CHECK(!util::pathExists(app + "/Contents/CodeResources"));
  }
}

TEST("an empty CFBundleExecutable counts as absent") {
  const harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  REQUIRE(ut::writeFile(
      app + "/Contents/Info.plist",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">"
      "<dict><key>CFBundleExecutable</key><string></string>"
      "<key>CFBundleIdentifier</key><string>test.app</string></dict>"
      "</plist>\n"));
  harness::runCodesign({"-f", "-s", "-", app});
  CHECK_EQ(setup.staple(app, setup.makeTicket(harness::entriesOfApp(app)))
               .status,
           0);
}

TEST("an app and a disk image that are signed with a certificate") {
  harness::Setup setup;
  const harness::TestPKI pki = harness::makeTestPKI();
  int calls = 0;
  const auto verify = setup.trust.verifyCMS;
  setup.trust.verifyCMS =
      [&](const signature::EmbeddedSignature &embedded,
          std::vector<requirements::Certificate> &certificates,
          std::string &detail) {
        ++calls;
        return verify(embedded, certificates, detail);
      };

  for (const bool isApp : {true, false}) {
    ut::Context context(isApp ? "app" : "disk image");
    const std::string path = isApp ? harness::makeApp("App", "arm64-exe")
                                   : harness::makeImage("a.dmg");
    sign(pki.identityPEM, path);
    const util::Bytes ticket = setup.makeTicket(
        isApp ? harness::entriesOfApp(path) : harness::entriesOfImage(path));
    calls = 0;
    CHECK_EQ(setup.staple(path, ticket).status, 0);
    CHECK(calls > 0);
    CHECK_EQ(setup.run({"validate", path}).status, 0);

    // A byte of the signature value, which is at the end of the CMS blob.
    const std::string code = isApp ? path + "/Contents/MacOS/App" : path;
    util::Bytes data = harness::readBytes(code);
    const size_t offset = findSignature(data, data.size());
    REQUIRE(offset < data.size());
    const uint32_t count = util::readBE32(&data[offset + 8]);
    size_t end = 0;

    for (uint32_t i = 0; i < count; ++i) {
      const uint8_t *index = &data[offset + 12 + 8 * i];

      if (util::readBE32(index) == signature::SlotSignature) {
        const size_t start = offset + util::readBE32(index + 4);
        end = start + util::readBE32(&data[start + 4]);
      }
    }

    REQUIRE(end > 0);
    data[end - 10] ^= 1;
    harness::writeBytes(code, data, 0755);
    CHECK_EQ(setup.run({"validate", path}).status, 66);
    const harness::Result result = setup.staple(path, ticket);
    CHECK_EQ(result.status, 66);
  }
}

TEST("a signer whose certificate chain does not verify is refused") {
  const harness::Setup setup;
  const harness::TestPKI pki = harness::makeTestPKI();
  x509::KeyFile intermediate;
  std::string error;
  REQUIRE(x509::readKeyFile(harness::readBytes(pki.intermediatePEM), "",
                            intermediate, error) == x509::PKCS12_OK);
  const util::Bytes &certificate = intermediate.certificates.front().der;

  for (const bool isApp : {true, false}) {
    ut::Context context(isApp ? "app" : "disk image");
    const std::string path = isApp ? harness::makeApp("App", "arm64-exe")
                                   : harness::makeImage("a.dmg");
    sign(pki.identityPEM, path);
    const util::Bytes ticket = setup.makeTicket(
        isApp ? harness::entriesOfApp(path) : harness::entriesOfImage(path));

    // The last byte of the intermediate's own signature. The CMS signature
    // does not cover the certificates.
    const std::string code = isApp ? path + "/Contents/MacOS/App" : path;
    util::Bytes data = harness::readBytes(code);
    const auto found = std::search(data.begin(), data.end(),
                                   certificate.begin(), certificate.end());
    REQUIRE(found != data.end());
    *(found + static_cast<std::ptrdiff_t>(certificate.size()) - 1) ^= 1;
    harness::writeBytes(code, data, 0755);
    const harness::Result result = setup.staple(path, ticket);
    CHECK_EQ(result.status, 66);
    CHECK_CONTAINS(result.err, "certificate");
  }
}
