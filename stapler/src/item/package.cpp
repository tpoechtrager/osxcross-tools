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

#include "item/package.h"

#include "common/base/platform/platform.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/xar-data.h"
#include "common/formats/archive/xar-ticket.h"
#include "common/formats/archive/xar.h"
#include "item/replace.h"

namespace item {

namespace {

class Package : public Item {
public:
  Package()
      : opened(), source(new archive::FileSource), end(0),
        algorithm(crypto::SHA1), expired(false) {}

  const char *getKind() const override { return "package"; }

  bool open(const std::string &file, std::string &error) {
    path = file;

    // Before the file is read, so that a later change is seen.
    if (!platform::getFileInfo(file, false, opened)) {
      error = "cannot be read";
      return false;
    }
    reader.setKeepTable(true);

    if (!source->open(file, error) || !reader.open(*source, error))
      return false;

    // The digest of the table is what the ticket names, so its type has to
    // be certain.
    const size_t size = reader.tocDigest().size();
    const uint32_t header = reader.headerChecksumAlgorithm();

    if (size == 20 && header == 1) {
      algorithm = crypto::SHA1;
    } else if (size == 32 && header == 3) {
      algorithm = crypto::SHA256;
    } else {
      error = "the package is not signed, or its checksum is not SHA-1 or "
              "SHA-256";
      return false;
    }

    return archive::getXarHeapEnd(reader, end, error) &&
           archive::inspectXarTail(*source, end, ticketData, error) !=
               archive::XAR_TAIL_UNKNOWN;
  }

  bool check(const Trust &trust, int64_t ticketTime, Error &error) override {
    archive::XarSignatureDetail detail;
    bool software = false;
    std::string reason;
    archive::XarSignatureStatus status = archive::inspectPackageSignature(
        reader, trust.time, trust.packageRoots, trust.timestampServices,
        detail, software, reason);

    // The ticket shows that the package existed at its time, so certificates
    // that have expired since are accepted then.
    expired = false;

    if (status != archive::XAR_SIGNATURE_VALID && detail.expired &&
        ticketTime == UnknownTicketTime) {
      expired = true;
      status = archive::XAR_SIGNATURE_VALID;
    } else if (status != archive::XAR_SIGNATURE_VALID && detail.expired) {
      detail = archive::XarSignatureDetail();
      status = archive::inspectPackageSignature(
          reader, ticketTime, trust.packageRoots, trust.timestampServices,
          detail, software, reason);
    }

    if (status == archive::XAR_SIGNATURE_MISSING) {
      error = Error(STATUS_BAD_ITEM, "the package is not signed");
      return false;
    }

    if (status != archive::XAR_SIGNATURE_VALID ||
        !archive::verifyXarMembers(reader, reason) ||
        !archive::verifyXarAttributes(reader, reason)) {
      error = Error(STATUS_BAD_ITEM,
                    "the signature of the package is not valid: " + reason);
      return false;
    }

    return true;
  }

  bool needsTicketTime() const override { return expired; }

  bool getLookupHash(crypto::HashAlgorithm &type, util::Bytes &hash,
                     Error &) const override {
    type = algorithm;
    hash = reader.tocDigest();
    hash.resize(20);
    return true;
  }

  bool covers(const ticket::Ticket &ticket, std::vector<std::string> &,
              std::string &error) const override {
    if (ticket::contains(ticket, algorithm, reader.tocDigest()))
      return true;

    error = "the ticket is not for this package";
    return false;
  }

  bool write(const Ticket &ticket, const Trust &trust, Error &error) override {
    if (!checkReplaceable(path, opened, error))
      return false;

    const ReadOld read = [this](uint64_t offset, uint8_t *data, size_t size) {
      std::string reason;
      return source->read(offset, data, size, reason);
    };
    const auto verify = [&](const std::string &temporary, Error &failure) {
      Package written;
      std::string reason;
      Error checked;

      if (written.open(temporary, reason) &&
          written.getTicket() == ticket.data &&
          written.check(trust, ticket.parsed.time, checked))
        return true;

      failure = Error(STATUS_CANNOT_WRITE,
                      "the new file does not pass the checks: " + reason +
                          checked.message);
      return false;
    };

    return replaceFile(path, opened, read, end,
                       archive::makeXarTicketTrailer(ticket.data), verify,
                       [this] { source.reset(); }, trust,
                       error);
  }

private:
  std::string path;
  platform::FileInfo opened;
  std::unique_ptr<archive::FileSource> source;
  archive::XarReader reader;
  uint64_t end;
  crypto::HashAlgorithm algorithm;
  // check() left an expired certificate for the time of the ticket.
  bool expired;
};

} // unnamed namespace

std::unique_ptr<Item> openPackage(const std::string &path, Error &error) {
  std::unique_ptr<Package> package(new Package);
  std::string reason;

  if (!package->open(path, reason)) {
    error = Error(STATUS_BAD_ITEM, reason);
    return nullptr;
  }

  return std::unique_ptr<Item>(package.release());
}

} // namespace item
