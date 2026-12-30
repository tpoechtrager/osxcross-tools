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

#ifndef OSXCROSS_STAPLER_ITEM_ITEM_H
#define OSXCROSS_STAPLER_ITEM_ITEM_H

// A thing that a ticket of the notary service can be attached to: an
// executable bundle (bundle.h), a disk image (disk-image.h) or a flat
// package (package.h).

#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "common/base/http/http.h"
#include "common/base/util/bytes.h"
#include "common/codesign/ticket/ticket.h"
#include "common/codesign/verify/signature.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/xar-signature.h"

namespace item {

// The exit statuses, those of sysexits.h that Apple's stapler names.
enum ExitStatus {
  STATUS_OK = 0,
  STATUS_USAGE = 64,
  STATUS_BAD_DATA = 65,      // the supplied ticket
  STATUS_BAD_ITEM = 66,      // missing, unsupported or not valid
  STATUS_NOT_NOTARIZED = 68, // no ticket for this software
  STATUS_CANNOT_WRITE = 73
};

struct Error {
  Error() : status(STATUS_BAD_ITEM) {}
  Error(ExitStatus status, const std::string &message)
      : status(status), message(message) {}

  ExitStatus status;
  std::string message;
};

// For Item::check(), before the ticket is known.
constexpr int64_t UnknownTicketTime = std::numeric_limits<int64_t>::min();

// What the program trusts. Only tests set anything but the values of
// getAppleTrust(): no option and no environment variable changes them.
struct Trust {
  std::vector<util::Bytes> ticketRoots;
  // More roots for the certificates of installers, besides Apple's.
  std::vector<util::Bytes> packageRoots;
  std::vector<archive::XarTimestampService> timestampServices;
  int64_t time; // now, in seconds since 1970
  // The check of a CMS signature of code and disk images.
  std::function<verify::Status(const signature::EmbeddedSignature &,
                               std::vector<requirements::Certificate> &,
                               std::string &)>
      verifyCMS;
  // How the request for a ticket is sent (service/lookup.h); tests answer it
  // themselves.
  std::function<http::Result(const http::Request &, http::Response &,
                             std::string &)>
      send;
  // Called before each step of writing a file; false makes the step fail.
  std::function<bool(const char *step)> onStep;
};

Trust getAppleTrust();

// A ticket whose signature was checked.
struct Ticket {
  util::Bytes data;
  ticket::Ticket parsed;
};

bool readTicket(const util::Bytes &data, const Trust &trust, Ticket &ticket,
                std::string &error);

class Item {
public:
  virtual ~Item() {}

  // "bundle", "disk image" or "package".
  virtual const char *getKind() const = 0;

  // The ticket that is attached; empty if there is none.
  const util::Bytes &getTicket() const { return ticketData; }

  // Checks the signature of the item and of everything that it signs, except
  // the resources and nested code of a bundle. 'ticketTime' is the time of
  // the ticket, at which an expired certificate of a package may still be
  // accepted. With UnknownTicketTime such a certificate is accepted for now,
  // and needsTicketTime() says so.
  virtual bool check(const Trust &trust, int64_t ticketTime,
                     Error &error) = 0;

  // Whether check() has to be called again with the time of the ticket.
  virtual bool needsTicketTime() const { return false; }

  // The hash by which Apple's ticket service knows the item, after check().
  virtual bool getLookupHash(crypto::HashAlgorithm &algorithm,
                             util::Bytes &hash, Error &error) const = 0;

  // Whether the ticket is that of this item, which check() has accepted.
  // 'notes' gets what the ticket does not name besides.
  virtual bool covers(const ticket::Ticket &ticket,
                      std::vector<std::string> &notes,
                      std::string &error) const = 0;

  // Attaches the ticket, after check(). The item is left as it was on an
  // error.
  virtual bool write(const Ticket &ticket, const Trust &trust,
                     Error &error) = 0;

protected:
  util::Bytes ticketData;
};

// getLookupHash() of signed code: the CDHash of the CodeDirectory that
// identifies the first architecture. A ticket names all of them.
bool getCodeLookupHash(const std::vector<verify::VerifiedCode> &verified,
                       crypto::HashAlgorithm &algorithm, util::Bytes &hash,
                       Error &error);

// Reads the structure of the item at 'path' and the ticket that it has. With
// 'forWriting', a symbolic link in a bundle is STATUS_CANNOT_WRITE; write()
// refuses other files that cannot be replaced safely.
std::unique_ptr<Item> openItem(const std::string &path, bool forWriting,
                               Error &error);

} // namespace item

#endif // OSXCROSS_STAPLER_ITEM_ITEM_H
