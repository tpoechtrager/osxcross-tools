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

#include <cstring>

namespace archive {

namespace {

constexpr size_t TrailerSize = 16;
constexpr uint16_t TypeEnd = 1;
constexpr uint16_t TypeTicket = 2;
constexpr int MaxRecords = 16;

void appendRecord(util::Bytes &out, uint16_t type, uint32_t size) {
  uint8_t record[TrailerSize] = {'t', '8', 'l', 'r'};
  util::writeLE16(record + 4, 1);
  util::writeLE16(record + 6, type);
  util::writeLE32(record + 8, size);
  out.insert(out.end(), record, record + TrailerSize);
}

} // unnamed namespace

util::Bytes makeXarTicketTrailer(const util::Bytes &ticket) {
  util::Bytes out;
  appendRecord(out, TypeEnd, 0);
  util::append(out, ticket);
  appendRecord(out, TypeTicket, static_cast<uint32_t>(ticket.size()));
  return out;
}

XarTail inspectXarTail(const Source &source, uint64_t end, util::Bytes &ticket,
                       std::string &error) {
  ticket.clear();
  const uint64_t total = source.size();

  if (end == total)
    return XAR_TAIL_NONE;

  const std::string unknown = "unknown data follows the package";

  if (end > total || total - end <= 2 * TrailerSize ||
      total - end - 2 * TrailerSize > MaxXarTicketSize) {
    error = unknown;
    return XAR_TAIL_UNKNOWN;
  }

  util::Bytes tail(static_cast<size_t>(total - end));

  if (!source.read(end, tail.data(), tail.size(), error))
    return XAR_TAIL_UNKNOWN;

  const util::Bytes found(tail.begin() + TrailerSize,
                          tail.end() - TrailerSize);

  if (tail != makeXarTicketTrailer(found)) {
    error = unknown;
    return XAR_TAIL_UNKNOWN;
  }

  ticket = found;
  return XAR_TAIL_TICKET;
}

bool readXarTicket(const Source &source, util::Bytes &ticket,
                   std::string &error) {
  ticket.clear();
  uint64_t end = source.size();

  for (int i = 0; i < MaxRecords && end >= TrailerSize; ++i) {
    uint8_t trailer[TrailerSize];

    if (!source.read(end - TrailerSize, trailer, TrailerSize, error))
      return false;

    if (memcmp(trailer, "t8lr", 4) != 0)
      return true;

    end -= TrailerSize;
    const uint16_t type = util::readLE16(trailer + 6);
    const uint32_t size = util::readLE32(trailer + 8);

    if (util::readLE16(trailer + 4) != 1 || size > end) {
      error = "invalid record after the package";
      return false;
    }

    if (type == TypeEnd)
      return true;

    end -= size;

    if (type != TypeTicket)
      continue;

    if (size == 0 || size > MaxXarTicketSize) {
      error = "invalid size of the ticket";
      return false;
    }

    ticket.resize(size);
    return source.read(end, ticket.data(), size, error);
  }

  return true;
}

} // namespace archive
