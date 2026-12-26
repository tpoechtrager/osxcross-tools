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

#include "common/formats/archive/xar-ticket.h"

#include "common/tests/harness/tickets.h"
#include "test-framework/test.h"

namespace {

bool readTicket(const util::Bytes &file, util::Bytes &ticket,
                std::string &error) {
  archive::MemorySource source(file);
  return archive::readXarTicket(source, ticket, error);
}

} // unnamed namespace

TEST("the ticket behind a package") {
  const util::Bytes ticket(100, 0x5a);
  const util::Bytes trailer = harness::makeXarTrailer(ticket);
  util::Bytes file(1000, 0x01);
  util::Bytes found(1, 1);
  std::string error;
  CHECK(readTicket(file, found, error));
  CHECK(found.empty());
  CHECK(readTicket(util::Bytes(), found, error));
  CHECK(found.empty());

  util::append(file, trailer);
  CHECK(readTicket(file, found, error));
  CHECK(found == ticket);

  // Only the record that ends the list.
  CHECK(readTicket(util::Bytes(trailer.begin(), trailer.begin() + 16), found,
                   error));
  CHECK(found.empty());

  // A record of another type before the ticket is skipped.
  util::Bytes other = harness::makeXarTrailer(util::Bytes(50, 0x77));
  other[other.size() - 10] = 9;
  util::Bytes both = file;
  both.insert(both.end(), other.begin() + 16, other.end());
  CHECK(readTicket(both, found, error));
  CHECK(found == ticket);
}

TEST("damaged records behind a package") {
  const util::Bytes good = harness::makeXarTrailer(util::Bytes(100, 0x5a));
  const struct {
    size_t fromEnd;
    uint8_t value;
    const char *message;
  } cases[] = {
      {12, 2, "invalid record after the package"},
      {8, 200, "invalid record after the package"},
      {5, 0x7f, "invalid record after the package"},
      {8, 0, "invalid size of the ticket"},
  };

  for (const auto &entry : cases) {
    ut::Context context(std::to_string(entry.fromEnd));
    util::Bytes file = good;
    file[file.size() - entry.fromEnd] = entry.value;
    util::Bytes ticket;
    std::string error;
    CHECK(!readTicket(file, ticket, error));
    CHECK_EQ(error, entry.message);
  }
}
