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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_TICKET_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_TICKET_H

// The ticket of Apple's notary service that "stapler staple" puts behind the
// heap of a package. It consists of records, each with a trailer of 16
// bytes, so that they are read from the end of the file:
//
//   the data, "t8lr", u16 version (1), u16 type, u32 size of the data, u32
//
// with little-endian integers. The last record (type 2) is the ticket, the
// one before it (type 1) is empty and ends the list.

#include <string>

#include "common/base/util/bytes.h"
#include "common/formats/archive/source.h"

namespace archive {

// Reads the ticket of a package, for ticket::parse(). A package without one
// is no error and leaves 'ticket' empty.
bool readXarTicket(const Source &source, util::Bytes &ticket,
                   std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_TICKET_H
