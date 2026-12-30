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

#include "program/program.h"

#include <cerrno>
#include <ostream>

#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/file.h"
#include "common/formats/archive/xar-ticket.h"
#include "program/options.h"
#include "service/lookup.h"

namespace program {

namespace {

const char *const Usage =
    "Usage: stapler staple [-q] [-v] path\n"
    "\tRetrieves a ticket and attaches it to the supported file\n"
    "\tformat at path.\n"
    "\n"
    "Usage: stapler validate [-q] [-v] path\n"
    "\tValidates an existing stapled ticket.\n"
    "\n"
    "Supported file formats are: UDIF disk images, code-signed executable\n"
    "bundles, and signed \"flat\" installer packages.\n";

class Command {
public:
  Command(const Options &options, std::ostream &out, const item::Trust &trust)
      : options(options), out(out), trust(trust) {}

  bool staple(item::Error &error) {
    std::unique_ptr<item::Item> target;
    item::Ticket ticket;

    if (options.hasTicket) {
      if (!readSuppliedTicket(ticket, error))
        return false;

      target = item::openItem(options.path, true, error);

      if (!target || !target->check(trust, ticket.parsed.time, error))
        return false;
    } else {
      // The item is checked first, so that nothing is asked for one that
      // could not be stapled.
      target = item::openItem(options.path, true, error);

      if (!target ||
          !target->check(trust, item::UnknownTicketTime, error) ||
          !fetchTicket(*target, ticket, error) ||
          (target->needsTicketTime() &&
           !target->check(trust, ticket.parsed.time, error)))
        return false;
    }

    if (!checkCoverage(*target, ticket, item::STATUS_NOT_NOTARIZED, error))
      return false;

    if (target->getTicket() == ticket.data) {
      note("The " + std::string(target->getKind()) +
           " already has this ticket; nothing was written.");
      return true;
    }

    if (!target->write(ticket, trust, error))
      return false;

    note("The ticket was attached to the " +
         std::string(target->getKind()) + ".");
    return true;
  }

  bool validate(item::Error &error) {
    std::unique_ptr<item::Item> target =
        item::openItem(options.path, false, error);

    if (!target)
      return false;

    if (target->getTicket().empty()) {
      error = item::Error(item::STATUS_BAD_ITEM,
                          std::string("the ") + target->getKind() +
                              " has no ticket");
      return false;
    }

    item::Ticket ticket;
    std::string reason;

    if (!item::readTicket(target->getTicket(), trust, ticket, reason)) {
      error = item::Error(item::STATUS_BAD_ITEM, "the ticket: " + reason);
      return false;
    }

    if (!target->check(trust, ticket.parsed.time, error) ||
        !checkCoverage(*target, ticket, item::STATUS_BAD_ITEM, error))
      return false;

    note("The ticket is signed by Apple's notary service and names this " +
         std::string(target->getKind()) + ", whose signature is valid.");
    note("Revocation cannot be seen, and the ticket was not compared with "
         "Apple's service.");
    return true;
  }

private:
  bool readSuppliedTicket(item::Ticket &ticket, item::Error &error) const {
    util::Bytes data;
    std::string reason;

    if (!util::readRegularFile(platform::normalizePath(options.ticket), data,
                               archive::MaxXarTicketSize, true))
      reason = platform::getErrorMessage(errno);
    else if (item::readTicket(data, trust, ticket, reason))
      return true;

    error = item::Error(item::STATUS_BAD_DATA, options.ticket + ": " + reason);
    return false;
  }

  bool fetchTicket(const item::Item &target, item::Ticket &ticket,
                   item::Error &error) {
    crypto::HashAlgorithm algorithm = crypto::SHA256;
    util::Bytes hash;

    if (!target.getLookupHash(algorithm, hash, error))
      return false;

    const std::string name = service::makeRecordName(algorithm, hash);
    note("Asking Apple's ticket service for the record " + name + ".");
    util::Bytes data;
    std::string reason;

    if (!service::lookupTicket(trust, name, data, reason)) {
      error = item::Error(item::STATUS_NOT_NOTARIZED, reason);
      return false;
    }

    if (!item::readTicket(data, trust, ticket, reason)) {
      error = item::Error(item::STATUS_NOT_NOTARIZED,
                          "the ticket of the service is not valid: " + reason);
      return false;
    }

    return true;
  }

  bool checkCoverage(const item::Item &target, const item::Ticket &ticket,
                     item::ExitStatus status, item::Error &error) {
    std::vector<std::string> notes;
    std::string reason;

    if (!target.covers(ticket.parsed, notes, reason)) {
      error = item::Error(status, reason);
      return false;
    }

    for (const std::string &text : notes)
      note("Note: " + text + ".");

    return true;
  }

  void note(const std::string &text) {
    if (options.verbose)
      out << text << "\n";
  }

  const Options &options;
  std::ostream &out;
  const item::Trust &trust;
};

} // unnamed namespace

int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err, const item::Trust &trust) {
  Options options;

  if (!parseOptions(args, options)) {
    err << Usage;
    return item::STATUS_USAGE;
  }

  if (options.command == Options::COMMAND_VERSION) {
    out << util::formatBuildInfo("stapler");
    return item::STATUS_OK;
  }

  platform::FileInfo info;

  if (!platform::getFileInfo(platform::normalizePath(options.path), false,
                             info) &&
      errno == ENOENT) {
    if (!options.quiet)
      out << "File " << options.path << " does not exist.\n";

    return item::STATUS_BAD_ITEM;
  }

  Command command(options, out, trust);
  item::Error error;
  const bool ok = options.command == Options::COMMAND_STAPLE
                      ? command.staple(error)
                      : command.validate(error);

  if (ok)
    return item::STATUS_OK;

  if (!options.quiet)
    err << "stapler: " << options.path << ": " << error.message << "\n";

  return error.status;
}

} // namespace program
