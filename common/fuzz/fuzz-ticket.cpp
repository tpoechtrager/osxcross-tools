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

// libFuzzer target for what "stapler" reads (see fuzz.cpp for the others).
// The first byte selects:
//
//   0  a notary ticket
//   1  a XAR archive with what follows it: the end of its heap and the
//      records of a ticket behind it
//   2  a UDIF disk image: its trailer and the entries of its signature

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/dmg/image.h"
#include "common/codesign/ticket/ticket.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/xar-data.h"
#include "common/formats/archive/xar-ticket.h"
#include "common/formats/archive/xar.h"

namespace {

void check(bool ok) {
  if (!ok)
    std::abort();
}

void readTicket(const util::Bytes &data) {
  ticket::Ticket parsed;
  std::string error;

  if (ticket::parse(data, parsed, error))
    ticket::contains(parsed, crypto::SHA1, util::Bytes(20, 0));
}

void readPackage(const util::Bytes &data) {
  archive::MemorySource source(data);
  util::Bytes ticket;
  std::string error;
  archive::readXarTicket(source, ticket, error);
  archive::XarReader reader;
  reader.setKeepTable(true);
  uint64_t end = 0;

  if (!reader.open(source, error) ||
      !archive::getXarHeapEnd(reader, end, error))
    return;

  check(end <= data.size());

  if (archive::inspectXarTail(source, end, ticket, error) ==
      archive::XAR_TAIL_TICKET) {
    // Writing the ticket again gives the bytes that were read.
    const util::Bytes trailer = archive::makeXarTicketTrailer(ticket);
    check(trailer ==
          util::Bytes(data.begin() + static_cast<ptrdiff_t>(end), data.end()));
  }
}

void readImage(const util::Bytes &data) {
  dmg::MemorySource source(data);
  dmg::Image image;
  std::vector<blob::Entry> entries;
  std::string error;

  if (!dmg::parseUdifImage(source, image, error) ||
      !dmg::readDiskImageBlobs(source, image, entries, error))
    return;

  if (image.signatureSize)
    check(blob::makeSuperBlob(blob::MagicEmbeddedSignature, entries).size() ==
          image.signatureSize);
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size == 0)
    return 0;

  const util::Bytes input(data + 1, data + size);

  switch (data[0] % 3) {
  case 0:
    readTicket(input);
    break;
  case 1:
    readPackage(input);
    break;
  default:
    readImage(input);
  }

  return 0;
}
