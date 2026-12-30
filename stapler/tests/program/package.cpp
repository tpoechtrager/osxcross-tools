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

#include <ctime>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/xar-sign.h"
#include "common/formats/compress/sink.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/xar-fixtures.h"
#include "harness/fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

x509::Identity readIdentity(const std::string &path) {
  std::string error;
  x509::KeyFile contents;
  REQUIRE(x509::readKeyFile(harness::readBytes(path), "", contents, error) ==
          x509::PKCS12_OK);
  const std::vector<x509::Identity> identities =
      x509::buildIdentities(contents);
  REQUIRE(identities.size() == 1u);
  return identities.front();
}

// The package signed by an installer identity of the test PKI, which the
// setup trusts.
std::string makePackage(harness::Setup &setup, const std::string &name) {
  const std::string pki = harness::makeApplePKI();
  const x509::Identity identity =
      readIdentity(pki + "/developer-id-installer-identity.pem");
  x509::KeyFile root;
  std::string error;
  REQUIRE(x509::readKeyFile(harness::readBytes(pki + "/root.pem"), "", root,
                            error) == x509::PKCS12_OK);
  setup.trust.packageRoots = {root.certificates.front().der};

  const util::Bytes data = util::toBytes(harness::makeUnsignedPackage());
  archive::MemorySource source(data);
  archive::XarSignSettings settings;
  settings.identity = &identity;
  settings.signingTime = static_cast<int64_t>(std::time(nullptr));
  compress::MemorySink sink;
  REQUIRE(archive::signXar(source, settings, sink, error));
  const std::string path = ut::tmpDir() + "/" + name;
  harness::writeBytes(path, sink.bytes);
  setup.trust.time = static_cast<int64_t>(std::time(nullptr)) + 60;
  return path;
}

} // unnamed namespace

TEST("staple and validate a signed package") {
  harness::Setup setup;
  const std::string package = makePackage(setup, "a.pkg");
  const util::Bytes unstapled = harness::readBytes(package);
  harness::Result result = setup.run({"validate", package});
  CHECK_EQ(result.status, 66);
  CHECK_CONTAINS(result.err, "has no ticket");

  const util::Bytes ticket =
      setup.makeTicket(harness::entriesOfPackage(package));
  result = setup.staple(package, ticket);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.status, 0);
  // Exactly the records behind the package, as an independent writer makes
  // them.
  util::Bytes expected = unstapled;
  util::append(expected, harness::makeXarTrailer(ticket));
  CHECK(harness::readBytes(package) == expected);
  CHECK_EQ(setup.run({"validate", package}).status, 0);

  platform::FileInfo first, second;
  REQUIRE(platform::getFileInfo(package, false, first));
  CHECK_EQ(setup.staple(package, ticket).status, 0);
  REQUIRE(platform::getFileInfo(package, false, second));
  CHECK_EQ(first.file, second.file);

  std::vector<harness::TicketEntry> more = harness::entriesOfPackage(package);
  more.emplace_back(2, util::Bytes(20, 7));
  const util::Bytes newer = setup.makeTicket(more);
  CHECK_EQ(setup.staple(package, newer).status, 0);
  expected = unstapled;
  util::append(expected, harness::makeXarTrailer(newer));
  CHECK(harness::readBytes(package) == expected);
}

TEST("packages that are not stapled") {
  harness::Setup setup;
  const std::string package = makePackage(setup, "a.pkg");
  const util::Bytes original = harness::readBytes(package);
  const util::Bytes ticket =
      setup.makeTicket(harness::entriesOfPackage(package));

  const auto expect = [&](const util::Bytes &content, int status,
                          const char *message) {
    ut::Context context(message);
    harness::writeBytes(package, content);
    const harness::Result result = setup.staple(package, ticket);
    CHECK_EQ(result.status, status);
    CHECK_CONTAINS(result.err, message);
    CHECK(harness::readBytes(package) == content);
  };

  // Bytes behind the package, also a ticket in front of a second one.
  util::Bytes longer = original;
  longer.push_back(0);
  expect(longer, 66, "unknown data");
  longer = original;
  util::append(longer, harness::makeXarTrailer(ticket));
  util::append(longer, harness::makeXarTrailer(ticket));
  expect(longer, 66, "unknown data");

  // The last byte of the package is one of a member.
  util::Bytes damaged = original;
  damaged.back() ^= 1;
  expect(damaged, 66, "not valid");

  expect(util::toBytes(harness::makeUnsignedPackage()), 66, "not signed");

  // The header names another checksum than the table has.
  damaged = original;
  damaged[27] = 3;
  harness::writeBytes(package, damaged);
  CHECK_EQ(setup.staple(package, ticket).status, 66);

  harness::writeBytes(package, original);
  const harness::Result result = setup.staple(
      package, setup.makeTicket({{1, util::Bytes(20, 7)}}));
  CHECK_EQ(result.status, 68);
  CHECK_CONTAINS(result.err, "not for this package");

  // Without the root of its signer.
  setup.trust.packageRoots.clear();
  expect(original, 66, "not valid");
}

TEST("a step that fails leaves the package as it was") {
  harness::Setup setup;
  const std::string package = makePackage(setup, "a.pkg");
  const std::string before = harness::readText(package);
  const util::Bytes ticket =
      setup.makeTicket(harness::entriesOfPackage(package));

  for (const char *step : {"create", "write", "check", "rename"}) {
    ut::Context context(step);
    setup.trust.onStep = [step](const char *current) {
      return std::string(current) != step;
    };
    CHECK_EQ(setup.staple(package, ticket).status, 73);
    CHECK_EQ(harness::readText(package), before);
  }
}
