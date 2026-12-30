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

#include "item/disk-image.h"

#include <algorithm>

#include "common/base/platform/platform.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/dmg/image.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/verify/disk-image.h"
#include "common/codesign/verify/notarization.h"
#include "item/replace.h"

namespace item {

namespace {

// The bytes before the ticket in its blob: magic and length.
const size_t BlobHeaderSize = 8;

class DiskImage : public Item {
public:
  DiskImage() : opened(), source(new dmg::FileSource) {}

  const char *getKind() const override { return "disk image"; }

  bool open(const std::string &file, std::string &error) {
    path = file;

    // Before the file is read, so that a later change is seen.
    if (!platform::getFileInfo(file, false, opened)) {
      error = "cannot be read";
      return false;
    }

    if (!source->open(file)) {
      error = "cannot be read";
      return false;
    }

    if (!dmg::parseUdifImage(*source, image, error))
      return false;

    if (!image.signatureSize || image.ticketOnly) {
      // Nothing in an image that is not signed says which ticket is its own.
      error = image.ticketOnly
                  ? "the disk image is not signed; no way is known to check "
                    "that the ticket belongs to this image (sign it before "
                    "notarization)"
                  : "the disk image is not signed (sign it before "
                    "notarization)";
      return false;
    }

    if (!dmg::readDiskImageBlobs(*source, image, entries, error))
      return false;

    for (const blob::Entry &entry : entries) {
      if (entry.type != signature::SlotTicket)
        continue;

      if (entry.payload.size() <= BlobHeaderSize ||
          blob::getMagic(entry.payload) != blob::MagicBlobWrapper) {
        error = "invalid ticket in the signature of the disk image";
        return false;
      }

      ticketData.assign(entry.payload.begin() + BlobHeaderSize,
                        entry.payload.end());
    }

    return true;
  }

  bool check(const Trust &trust, int64_t, Error &error) override {
    verify::Options options;
    options.verifyCMS = trust.verifyCMS;
    result = verify::Result();
    verify::verifyParsedDiskImage(*source, image, options, result);

    if (result.status == verify::VALID)
      return true;

    const char *message = verify::getMessage(result.status);
    error = Error(STATUS_BAD_ITEM,
                  std::string(message ? message : "invalid signature") +
                      (result.detail.empty() ? "" : ": " + result.detail));
    return false;
  }

  bool getLookupHash(crypto::HashAlgorithm &algorithm, util::Bytes &hash,
                     Error &error) const override {
    return getCodeLookupHash(result.verified, algorithm, hash, error);
  }

  bool covers(const ticket::Ticket &ticket, std::vector<std::string> &notes,
              std::string &error) const override {
    return verify::checkTicketCoverage(ticket, result.verified, notes, error);
  }

  bool write(const Ticket &ticket, const Trust &trust, Error &error) override {
    if (!checkReplaceable(path, opened, error))
      return false;

    const util::Bytes signature = makeSignature(ticket.data);

    if (signature.size() > dmg::MaxSignatureSize) {
      error = Error(STATUS_CANNOT_WRITE, "the signature would be too large");
      return false;
    }

    util::Bytes suffix = signature;
    util::append(suffix, dmg::makeTrailer(image, signature.size()));

    const ReadOld read = [this](uint64_t offset, uint8_t *data, size_t size) {
      return source->read(offset, data, size);
    };
    const auto verify = [&](const std::string &temporary, Error &failure) {
      DiskImage written;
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

    return replaceFile(path, opened, read, image.dataEnd, suffix, verify,
                       [this] { source.reset(); }, trust, error);
  }

private:
  // The signature with this ticket; the other entries stay as they are.
  util::Bytes makeSignature(const util::Bytes &ticket) const {
    std::vector<blob::Entry> changed = entries;
    changed.erase(std::remove_if(changed.begin(), changed.end(),
                                 [](const blob::Entry &entry) {
                                   return entry.type == signature::SlotTicket;
                                 }),
                  changed.end());
    const auto after = std::find_if(changed.begin(), changed.end(),
                                    [](const blob::Entry &entry) {
                                      return entry.type > signature::SlotTicket;
                                    });
    changed.insert(after,
                   {signature::SlotTicket,
                    blob::make(blob::MagicBlobWrapper, ticket)});
    return blob::makeSuperBlob(blob::MagicEmbeddedSignature, changed);
  }

  std::string path;
  platform::FileInfo opened;
  std::unique_ptr<dmg::FileSource> source;
  dmg::Image image;
  std::vector<blob::Entry> entries;
  verify::Result result;
};

} // unnamed namespace

bool isDiskImage(const std::string &path) {
  dmg::FileSource source;
  return source.open(path) && dmg::hasUdifTrailer(source);
}

std::unique_ptr<Item> openDiskImage(const std::string &path, Error &error) {
  std::unique_ptr<DiskImage> disk(new DiskImage);
  std::string reason;

  if (!disk->open(path, reason)) {
    error = Error(STATUS_BAD_ITEM, reason);
    return nullptr;
  }

  return std::unique_ptr<Item>(disk.release());
}

} // namespace item
