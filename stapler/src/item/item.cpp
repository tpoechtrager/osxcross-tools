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

#include "item/item.h"

#include <cerrno>
#include <ctime>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/codesign/verify/cms.h"
#include "common/codesign/verify/directory.h"
#include "common/formats/archive/apple-roots.h"
#include "item/bundle.h"
#include "item/disk-image.h"
#include "item/package.h"
#include "service/lookup.h"

namespace item {

Trust getAppleTrust() {
  Trust trust;

  for (const archive::AppleRootCertificate &root :
       archive::getAppleRootCertificates())
    trust.ticketRoots.push_back(root.der);

  trust.time = static_cast<int64_t>(std::time(nullptr));
  trust.verifyCMS = verify::verifyCMS;
  trust.send = service::send;
  return trust;
}

bool readTicket(const util::Bytes &data, const Trust &trust, Ticket &ticket,
                std::string &error) {
  ticket.data = data;
  return ticket::parse(data, ticket.parsed, error) &&
         ticket::verify(ticket.parsed, trust.ticketRoots, error);
}

bool getCodeLookupHash(const std::vector<verify::VerifiedCode> &verified,
                       crypto::HashAlgorithm &algorithm, util::Bytes &hash,
                       Error &error) {
  if (!verified.empty()) {
    util::Bytes blob;
    const signature::CodeDirectory &best =
        verify::getBestDirectory(verified.front().getSignature(), &blob);

    if (best.hashType == signature::HashTypeSHA1 ||
        best.hashType == signature::HashTypeSHA256) {
      algorithm = signature::getHashAlgorithm(best.hashType);
      hash = signature::getCDHash(blob, best.hashType);
      return true;
    }
  }

  error = Error(STATUS_BAD_ITEM, "no hash of the code that a ticket can name");
  return false;
}

std::unique_ptr<Item> openItem(const std::string &path, bool forWriting,
                               Error &error) {
  const std::string native = platform::normalizePath(path);
  platform::FileInfo info;

  if (!platform::getFileInfo(native, true, info)) {
    error = Error(STATUS_BAD_ITEM, platform::getErrorMessage(errno));
    return nullptr;
  }

  if (info.type == platform::FILE_DIRECTORY)
    return openBundle(native, forWriting, error);

  if (info.type != platform::FILE_REGULAR) {
    error = Error(STATUS_BAD_ITEM, "unsupported file type");
    return nullptr;
  }

  util::Bytes start;

  if (!util::readRegularFileStart(native, start, 8, true)) {
    error = Error(STATUS_BAD_ITEM, platform::getErrorMessage(errno));
    return nullptr;
  }

  const std::string magic(start.begin(), start.end());

  if (magic.compare(0, 4, "xar!") == 0)
    return openPackage(native, error);

  if (magic == "encrcdsa") {
    error = Error(STATUS_BAD_ITEM, "encrypted disk images are not supported");
    return nullptr;
  }

  if (isDiskImage(native))
    return openDiskImage(native, error);

  error = Error(STATUS_BAD_ITEM, "not a supported file format");
  return nullptr;
}

} // namespace item
