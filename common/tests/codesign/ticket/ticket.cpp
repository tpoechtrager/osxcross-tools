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

#include "common/codesign/ticket/ticket.h"

#include <ctime>
#include <functional>

#include "common/tests/harness/tickets.h"
#include "test-framework/test.h"

namespace {

const util::Bytes Hash1(20, 0x11);
const util::Bytes Hash2(20, 0x22);

util::Bytes makePayload(int64_t time) {
  return harness::makeTicketPayload({{1, Hash1}, {2, Hash2}, {7, Hash1}},
                                    time);
}

} // unnamed namespace

TEST("a ticket is read and its signature checked") {
  const harness::TicketAuthority authority = harness::makeTicketAuthority();
  const int64_t now = time(nullptr);
  util::Bytes data = harness::signTicket(authority, makePayload(now));
  data.insert(data.end(), 2, 0);
  ticket::Ticket ticket;
  std::string error;
  REQUIRE(ticket::parse(data, ticket, error));
  CHECK_EQ(ticket.time, now);
  REQUIRE(ticket.entries.size() == 3);
  CHECK_EQ(ticket.entries[2].algorithm, crypto::UNKNOWN_HASH_ALGORITHM);
  REQUIRE(ticket.certificates.size() == 2);
  CHECK_EQ(ticket.certificates[0].commonName, "Test ticket-signer");
  CHECK(ticket::verify(ticket, {authority.rootDER}, error));

  CHECK(ticket::contains(ticket, crypto::SHA1, Hash1));
  CHECK(!ticket::contains(ticket, crypto::SHA256, Hash1));
  CHECK(!ticket::contains(ticket, crypto::SHA1, Hash2));
  // A whole SHA-256 is compared by its first 20 bytes.
  util::Bytes whole = Hash2;
  whole.resize(32, 0x33);
  CHECK(ticket::contains(ticket, crypto::SHA256, whole));
  CHECK(!ticket::contains(ticket, crypto::SHA256, util::Bytes(19, 0x22)));
}

TEST("a ticket that was changed does not verify") {
  const harness::TicketAuthority authority = harness::makeTicketAuthority();
  const util::Bytes payload = makePayload(time(nullptr));
  const util::Bytes data = harness::signTicket(authority, payload);
  ticket::Ticket ticket;
  std::string error;
  REQUIRE(ticket::parse(data, ticket, error));
  const size_t start = ticket.signedData.size() - payload.size();

  // The time and a hash.
  for (size_t offset : {start + 16, start + 30}) {
    ut::Context context(std::to_string(offset));
    util::Bytes changed = data;
    changed[offset] ^= 1;
    REQUIRE(ticket::parse(changed, ticket, error));
    CHECK(!ticket::verify(ticket, {authority.rootDER}, error));
    CHECK_EQ(error, "the signature of the ticket does not match");
  }
}

TEST("only a signer of the notary service is accepted") {
  const struct {
    const char *name;
    const char *signer;
    const char *intermediate;
    int64_t days; // from now
    bool valid;
  } cases[] = {
      {"right", harness::TicketSignerExtension, harness::TicketCAExtension,
       0, true},
      {"signer", "1.2.840.113635.100.6.1.13=ASN1:NULL\n",
       harness::TicketCAExtension, 0, false},
      {"issuer", harness::TicketSignerExtension,
       "1.2.840.113635.100.6.2.6=ASN1:NULL\n", 0, false},
      {"expired", harness::TicketSignerExtension, harness::TicketCAExtension,
       4000, false},
      {"early", harness::TicketSignerExtension, harness::TicketCAExtension,
       -1, false},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.name);
    const harness::TicketAuthority authority = harness::makeTicketAuthority(
        entry.name, entry.signer, entry.intermediate);
    const int64_t when = time(nullptr) + entry.days * 86400;
    ticket::Ticket ticket;
    std::string error;
    REQUIRE(ticket::parse(
        harness::signTicket(authority, makePayload(when)), ticket, error));
    CHECK_EQ(ticket::verify(ticket, {authority.rootDER}, error), entry.valid);

    if (!entry.valid)
      CHECK_CONTAINS(error, "the signer of the ticket is not trusted: ");

    CHECK(!ticket::verify(ticket, {}, error));
  }
}

TEST("damaged tickets are refused") {
  const harness::TicketAuthority authority = harness::makeTicketAuthority();
  const util::Bytes payload = makePayload(1700000000);
  const util::Bytes good = harness::signTicket(authority, payload);
  ticket::Ticket ticket;
  std::string error;
  REQUIRE(ticket::parse(good, ticket, error));
  const size_t start = ticket.signedData.size() - payload.size();

  const struct {
    const char *message;
    std::function<void(util::Bytes &)> edit;
  } cases[] = {
      {"not a ticket", [](util::Bytes &data) { data[0] = 'x'; }},
      {"not a ticket", [](util::Bytes &data) { data.resize(15); }},
      {"unknown version of the ticket",
       [](util::Bytes &data) { data[4] = 2; }},
      {"the ticket is cut off",
       [=](util::Bytes &data) { data.resize(start + payload.size()); }},
      {"the ticket is cut off",
       [](util::Bytes &data) { util::writeLE32(&data[8], 0xffffffff); }},
      {"invalid certificates in the ticket",
       [](util::Bytes &data) { data[16] = 0x31; }},
      {"invalid payload of the ticket",
       [=](util::Bytes &data) { data[start] = 'x'; }},
      {"unknown version of the payload of the ticket",
       [=](util::Bytes &data) { data[start + 4] = 3; }},
      {"unknown version of the payload of the ticket",
       [=](util::Bytes &data) { data[start + 6] = 32; }},
      {"invalid number of entries in the ticket",
       [=](util::Bytes &data) { ++data[start + 8]; }},
      {"invalid time of the ticket",
       [=](util::Bytes &data) { data[start + 23] = 0x80; }},
      {"invalid signature of the ticket",
       [](util::Bytes &data) { data.pop_back(); }},
      {"data after the signature of the ticket",
       [](util::Bytes &data) { data.push_back(1); }},
      {"data after the signature of the ticket",
       [](util::Bytes &data) { data.insert(data.end(), 16, 0); }},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.message);
    util::Bytes data = good;
    entry.edit(data);
    CHECK(!ticket::parse(data, ticket, error));
    CHECK_EQ(error, entry.message);
  }

  // No length may lead to a read outside of the data.
  for (size_t size = 0; size < good.size(); ++size)
    CHECK(!ticket::parse(util::Bytes(good.begin(), good.begin() + size),
                         ticket, error));
}
