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

#ifndef OSXCROSS_STAPLER_SERVICE_LOOKUP_H
#define OSXCROSS_STAPLER_SERVICE_LOOKUP_H

// Asking Apple's ticket service for the ticket that names a hash. Apple does
// not document this request. It is that of a CloudKit public database
// without a login:
//
//   POST https://api.apple-cloudkit.com/database/1/
//        com.apple.gk.ticket-delivery/production/public/records/lookup
//   {"records":[{"recordName":"2/<type>/<hash>"}]}
//
// <hash> is the first 20 bytes of the hash in hexadecimal and <type> the
// number that a ticket has for it: 1 for SHA-1, 2 for SHA-256. The answer
// is JSON with status 200:
//
//   {"records":[{"recordName":"2/2/...", "recordType":"DeveloperIDTicket",
//     "fields":{"signedTicket":{"value":"<base64>","type":"BYTES"}}, ...}]}
//
// Both forms of the name have been seen to work: SHA-256 for an app and a
// signed disk image, SHA-1 for a package. A record that does not exist has
// "serverErrorCode":"NOT_FOUND" in place of the fields, as CloudKit
// documents it for records; this has not been seen.

#include <string>

#include "common/base/http/http.h"
#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "item/item.h"

namespace service {

// The transport of the released program: the request over https, with the
// certificate of the server checked. A redirect is not followed.
http::Result send(const http::Request &request, http::Response &response,
                  std::string &error);

// The name of the record for the hash, of which 20 bytes are used.
std::string makeRecordName(crypto::HashAlgorithm algorithm,
                           const util::Bytes &hash);

// Asks for the ticket with one request through trust.send. The ticket is
// whatever the service sent, and not checked.
bool lookupTicket(const item::Trust &trust, const std::string &recordName,
                  util::Bytes &ticket, std::string &error);

} // namespace service

#endif // OSXCROSS_STAPLER_SERVICE_LOOKUP_H
