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
#include "common/crypto/cms/cms.h"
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

TEST("staple fetches the ticket of a package") {
  harness::Setup setup;
  const std::string package = makePackage(setup, "a.pkg");
  const std::vector<harness::TicketEntry> entries =
      harness::entriesOfPackage(package);
  const std::string record = harness::recordOf(entries, 1);
  setup.answer(200,
               harness::makeAnswer(record, setup.makeTicket(entries)));
  const harness::Result result = setup.run({"staple", package});
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.status, 0);
  CHECK_EQ(setup.run({"validate", package}).status, 0);
  REQUIRE(setup.requests.size() == 1u);
  CHECK_EQ(util::toString(setup.requests.front().body),
           "{\"records\":[{\"recordName\":\"" + record + "\"}]}");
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

TEST("a package that changed since it was opened is not replaced") {
  harness::Setup setup;
  const std::string package = makePackage(setup, "a.pkg");
  item::Error error;
  item::Ticket ticket;
  std::string reason;
  REQUIRE(item::readTicket(
      setup.makeTicket(harness::entriesOfPackage(package)), setup.trust,
      ticket, reason));
  const std::unique_ptr<item::Item> opened =
      item::openItem(package, true, error);
  REQUIRE(opened != nullptr);
  REQUIRE(opened->check(setup.trust, ticket.parsed.time, error));
  util::Bytes changed = harness::readBytes(package);
  changed.push_back(0);
  harness::writeBytes(package, changed);
  CHECK(!opened->write(ticket, setup.trust, error));
  CHECK_EQ(error.status, item::STATUS_CANNOT_WRITE);
  CHECK(harness::readBytes(package) == changed);
}

TEST("an installer certificate that has expired since the ticket was made") {
  harness::Setup setup;
  // Without a time-stamp and an RSA signature the certificates have to be
  // valid now, or at the time of the ticket.
  const std::string pki = harness::makeApplePKI();
  const x509::Identity identity =
      readIdentity(pki + "/developer-id-installer-identity.pem");
  x509::KeyFile root;
  std::string error;
  REQUIRE(x509::readKeyFile(harness::readBytes(pki + "/root.pem"), "", root,
                            error) == x509::PKCS12_OK);
  setup.trust.packageRoots = {root.certificates.front().der};
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const int64_t year = 365 * 24 * 60 * 60;
  const std::string package = ut::tmpDir() + "/c.pkg";
  std::string contents =
      harness::makeCmsPackage([&](const std::string &digest) {
        util::Bytes der;
        std::string reason;
        REQUIRE(cms::signPackage(identity, util::toBytes(digest), now, der,
                                 reason));
        return util::toString(der);
      });
  // The header says SHA-1, which stapler asks for.
  contents[27] = 1;
  REQUIRE(ut::writeFile(package, contents));
  setup.authority = harness::makeTicketAuthority(
      "long", harness::TicketSignerExtension, harness::TicketCAExtension,
      "36500");
  setup.trust.ticketRoots = {setup.authority.rootDER};
  setup.trust.time = now + 13 * year;
  const std::string before = harness::readText(package);
  const std::vector<harness::TicketEntry> entries =
      harness::entriesOfPackage(package);

  harness::Result result = setup.staple(
      package, harness::signTicket(setup.authority, harness::makeTicketPayload(
                                                        entries,
                                                        now + 12 * year)));
  CHECK_EQ(result.status, 66);
  CHECK_CONTAINS(result.err, "has expired");
  CHECK_EQ(harness::readText(package), before);

  result = setup.staple(
      package, harness::signTicket(setup.authority, harness::makeTicketPayload(
                                                        entries, now + 60)));
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.status, 0);
  CHECK_EQ(setup.run({"validate", package}).status, 0);

  // The same with a ticket of the service, whose time is not known when it
  // is asked for.
  const std::string record = harness::recordOf(entries, 1);

  for (const bool inside : {true, false}) {
    ut::Context context(inside ? "inside" : "outside");
    REQUIRE(ut::writeFile(package, before));
    setup.requests.clear();
    setup.answer(200, harness::makeAnswer(
                          record,
                          harness::signTicket(
                              setup.authority,
                              harness::makeTicketPayload(
                                  entries, inside ? now + 60
                                                  : now + 12 * year))));
    result = setup.run({"staple", package});
    CHECK_EQ(result.status, inside ? 0 : 66);
    CHECK_EQ(setup.requests.size(), 1u);
    CHECK(inside || harness::readText(package) == before);
  }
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
