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
// A ticket has 21 bytes for each signed file.
constexpr uint32_t MaxTicketSize = 64 << 20;
constexpr int MaxRecords = 16;

} // unnamed namespace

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

    if (size == 0 || size > MaxTicketSize) {
      error = "invalid size of the ticket";
      return false;
    }

    ticket.resize(size);
    return source.read(end, ticket.data(), size, error);
  }

  return true;
}

} // namespace archive
