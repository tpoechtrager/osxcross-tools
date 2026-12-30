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

#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/xar-data.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "common/tests/harness/tickets.h"
#include "common/tests/harness/xar-fixtures.h"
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

TEST("writing the records of a ticket") {
  const util::Bytes ticket(3, 0x5a);
  const uint8_t expected[] = {
      // The record that ends the list, the ticket and its record.
      't', '8', 'l', 'r', 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      0x5a, 0x5a, 0x5a,
      't', '8', 'l', 'r', 1, 0, 2, 0, 3, 0, 0, 0, 0, 0, 0, 0};
  CHECK(archive::makeXarTicketTrailer(ticket) ==
        util::Bytes(expected, expected + sizeof(expected)));
  CHECK(harness::makeXarTrailer(ticket) ==
        archive::makeXarTicketTrailer(ticket));
}

TEST("only the records of one ticket are recognized behind a package") {
  const util::Bytes package(64, 0x01);
  const util::Bytes trailer = harness::makeXarTrailer(util::Bytes(100, 7));
  const auto inspect = [&](const util::Bytes &tail) {
    util::Bytes file = package;
    util::append(file, tail);
    archive::MemorySource source(file);
    util::Bytes ticket;
    std::string error;
    return archive::inspectXarTail(source, package.size(), ticket, error);
  };

  CHECK(inspect(util::Bytes()) == archive::XAR_TAIL_NONE);
  CHECK(inspect(trailer) == archive::XAR_TAIL_TICKET);

  // Unexplained bytes before, after and in the middle, and a ticket of no
  // bytes.
  util::Bytes junk(1, 0);
  util::append(junk, trailer);
  CHECK(inspect(junk) == archive::XAR_TAIL_UNKNOWN);
  junk = trailer;
  junk.push_back(0);
  CHECK(inspect(junk) == archive::XAR_TAIL_UNKNOWN);
  CHECK(inspect(util::Bytes(trailer.begin(), trailer.end() - 1)) ==
        archive::XAR_TAIL_UNKNOWN);
  junk = trailer;
  junk[15] = 1;
  CHECK(inspect(junk) == archive::XAR_TAIL_UNKNOWN);
  CHECK(inspect(harness::makeXarTrailer(util::Bytes())) ==
        archive::XAR_TAIL_UNKNOWN);
}

namespace {

// The end of the heap of an archive with this table and a heap of 'size'
// bytes, or -1.
long heapEnd(const std::string &table, size_t size, std::string &error) {
  const std::string data = harness::makeXar(table, std::string(size, 'x'));
  const util::Bytes bytes = util::toBytes(data);
  archive::MemorySource source(bytes);
  archive::XarReader reader;
  reader.setKeepTable(true);
  uint64_t end = 0;
  REQUIRE(reader.open(source, error));

  if (!archive::getXarHeapEnd(reader, end, error))
    return -1;

  return static_cast<long>(end - reader.heapOffset());
}

std::string range(const std::string &name, size_t offset, size_t size,
                  const std::string &sizeName = "size") {
  // The reader wants a <size> besides the <length> of an archived range.
  const std::string extra =
      sizeName == "size" ? std::string()
                         : "<size>" + std::to_string(size) + "</size>";
  return "<" + name + "><offset>" + std::to_string(offset) + "</offset><" +
         sizeName + ">" + std::to_string(size) + "</" + sizeName + ">" +
         extra + "</" + name + ">";
}

} // unnamed namespace

TEST("the end of the heap over all references") {
  std::string error;
  CHECK_EQ(heapEnd("", 10, error), 0);

  // A CMS signature behind the last file, an attribute behind it.
  const std::string file =
      "<file id=\"1\"><name>a</name><type>file</type>" +
      range("data", 20, 5, "length") + range("ea", 40, 8, "length") +
      "</file>";
  CHECK_EQ(heapEnd(range("checksum", 0, 20) + file, 100, error), 48);
  CHECK_EQ(heapEnd(file + range("x-signature", 60, 16), 100, error), 76);
  CHECK_EQ(heapEnd(range("signature", 90, 10), 100, error), 100);

  CHECK_EQ(heapEnd(range("signature", 90, 11), 100, error), -1);
  CHECK_CONTAINS(error, "beyond the file");
  CHECK_EQ(heapEnd(range("thing", 0, 1), 100, error), -1);
  CHECK_CONTAINS(error, "not understood");
  CHECK_EQ(heapEnd("<checksum><offset>x</offset><size>1</size></checksum>",
                   10, error),
           -1);
}

TEST("the checksums of the extended attributes") {
  const std::string content = "value";
  const std::string digest = util::toHex(
      crypto::hash(crypto::SHA1, util::toBytes(content)));
  const auto check = [&](const std::string &checksum) {
    const std::string table =
        "<file id=\"1\"><name>a</name><type>file</type><ea><name>n</name>"
        "<offset>0</offset><length>5</length><size>5</size>" + checksum +
        "</ea></file>";
    const util::Bytes bytes = util::toBytes(harness::makeXar(table, content));
    archive::MemorySource source(bytes);
    archive::XarReader reader;
    std::string error;
    REQUIRE(reader.open(source, error));
    return archive::verifyXarAttributes(reader, error);
  };
  const auto checksum = [](const std::string &value) {
    return "<archived-checksum style=\"sha1\">" + value +
           "</archived-checksum>";
  };
  CHECK(check(checksum(digest)));
  CHECK(!check(checksum(std::string(40, '0'))));
  CHECK(!check(""));
}
