/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "sign/detached.h"

#include "common/crypto/crypto.h"
#include "sign/common.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/code-directory.h"

namespace sign {

bool signDetached(const util::Bytes &code,
                  const std::string &derivedIdentifier,
                  const Options &options,
                  const signature::EmbeddedSignature *old,
                  util::Bytes &superBlob, std::string &error) {
  Metadata metadata;

  if (!makeMetadata(options, old, derivedIdentifier,
                    options.forceLibraryEntitlements, metadata, error))
    return false;

  Options detachedOptions = options;

  if (detachedOptions.hashTypes.empty())
    detachedOptions.hashTypes = {signature::HashTypeSHA1,
                                 signature::HashTypeSHA256};

  const uint64_t pageSize = options.hasPageSize ? options.pageSize : 0;
  const std::string teamID =
      options.signer ? options.signer->getTeamID() : std::string();
  const uint32_t specialCount = countSpecialSlots(
      metadata.blobs,
      options.hasResources ? signature::SlotResources : signature::SlotInfo);
  std::vector<util::Bytes> directoryBlobs;

  for (uint8_t type : detachedOptions.hashTypes) {
    signature::CodeDirectory directory;
    // The lowest version with the fields in use, as in Apple's
    // CodeDirectory::Builder.
    directory.version = teamID.empty() ? signature::VersionScatter
                                       : signature::VersionTeamID;
    directory.flags = metadata.flags;
    directory.identifier = metadata.identifier;
    directory.teamID = teamID;
    directory.hashType = type;
    directory.pageSizeLog2 = 0;

    for (uint64_t value = pageSize; value > 1; value >>= 1)
      ++directory.pageSizeLog2;

    directory.codeLimit = code.size();
    directory.specialSlots.resize(specialCount);

    if (options.hasInfoPlist)
      directory.specialSlots[signature::SlotInfo - 1] = signature::hashData(
          type, options.infoPlist.data(), options.infoPlist.size());

    if (options.hasResources)
      directory.specialSlots[signature::SlotResources - 1] =
          signature::hashData(type, options.resources.data(),
                              options.resources.size());

    for (const blob::Entry &entry : metadata.blobs)
      directory.specialSlots[entry.type - 1] =
          signature::hashData(type, entry.payload.data(), entry.payload.size());

    directory.codeSlots =
        signature::hashPages(code.data(), code.size(), pageSize, type);
    directoryBlobs.push_back(directory.encode());
  }

  // For generic code the wrapped resources live in the same SuperBlob.
  // The CodeDirectories above seal the unwrapped bytes.
  util::Bytes identification;

  if (options.external) {
    identification = crypto::hash(crypto::SHA1, code);

    if (options.hasResources)
      metadata.blobs.insert(metadata.blobs.begin() + 1,
                            {signature::SlotResources,
                             blob::make(blob::MagicBlobWrapper,
                                        options.resources)});
  }

  return makeSignature(detachedOptions, directoryBlobs, metadata.blobs,
                       superBlob, error, identification);
}

} // namespace sign
