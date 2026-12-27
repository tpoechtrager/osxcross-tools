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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#ifndef PKGUTIL_SIGNATURE_SIGNATURE_H
#define PKGUTIL_SIGNATURE_SIGNATURE_H

#include <ostream>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/timestamp-roots.h"

namespace signature {

// The roots of the tickets of Apple's notary service: Apple's own.
std::vector<util::Bytes> getTicketRoots();

// "pkgutil --check-signature <path>": prints the status of the signature of
// the package and its certificate chain to 'out' as Apple's pkgutil does,
// and the failures to open the package to 'err'. Returns the exit status: 0
// for a signature that is valid and trusted, 1 otherwise.
//
// Trust: Apple's roots with the policies of the installer identities and of
// Apple's software update signers, and the roots in the file named by
// OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS (certificates in PEM or DER, which
// stand for the roots that the system or the user trusts on a Mac). No
// revocation check. The RSA signature is checked too, which Apple's does not.
// A file of the variable that cannot be read or has no certificate is an error
// (on 'err', status 1) for every package.
//
// The line "Notarization:" needs a ticket in the package that verifies under
// 'ticketRoots' (tests pass their own) and names this package. Apple's
// pkgutil prints it also for a package without a ticket that the notary
// service knows.
//
// 'timestampServices' are those besides Apple's that are trusted for the
// time-stamps of installer signatures (tests pass their own).
int checkSignature(const std::string &path, std::ostream &out,
                   std::ostream &err,
                   const std::vector<util::Bytes> &ticketRoots =
                       getTicketRoots(),
                   const std::vector<archive::XarTimestampService>
                       &timestampServices =
                           archive::getOtherTimestampServices());

} // namespace signature

#endif // PKGUTIL_SIGNATURE_SIGNATURE_H
