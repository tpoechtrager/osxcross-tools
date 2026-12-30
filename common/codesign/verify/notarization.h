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

#ifndef OSXCROSS_COMMON_CODESIGN_VERIFY_NOTARIZATION_H
#define OSXCROSS_COMMON_CODESIGN_VERIFY_NOTARIZATION_H

// Whether a ticket of the notary service (ticket/ticket.h) is that of checked
// code.

#include <string>
#include <vector>

#include "common/codesign/ticket/ticket.h"
#include "common/codesign/verify/signature.h"

namespace verify {

// True if the ticket names the CodeDirectory that identifies each of the
// signatures (getBestDirectory()), one for each architecture of
// Result::verified. 'unnamed' gets a text for each other CodeDirectory that
// the ticket does not name. The ticket itself is not checked (see
// ticket::verify()). Fails for a CodeDirectory that identifies code and is
// neither SHA-1 nor SHA-256, which are the two types that a ticket has.
bool checkTicketCoverage(const ticket::Ticket &ticket,
                         const std::vector<VerifiedCode> &verified,
                         std::vector<std::string> &unnamed,
                         std::string &error);

} // namespace verify

#endif // OSXCROSS_COMMON_CODESIGN_VERIFY_NOTARIZATION_H
