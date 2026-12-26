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

#include "sign/dmg.h"

#include "common/crypto/crypto.h"
#include "dmg/dmg.h"
#include "sign/common.h"
#include "sign/identifier.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/embedded.h"

namespace sign {

namespace {

// The identifier without -i: the canonical name of the file. For ad-hoc
// signatures, Apple's codesign adds the SHA-1 of the trailer to a name
// without a dot (DiskImageRep::identification()).
std::string deriveImageIdentifier(const dmg::Image &image,
                                  const std::string &fileName,
                                  const Options &options) {
  util::Bytes identification;

  if (!options.signer)
    identification = crypto::hash(crypto::SHA1, image.trailer);

  return deriveIdentifier(fileName, options.prefix, util::Bytes(),
                          identification);
}

} // unnamed namespace

bool signDiskImage(util::Bytes &data, const std::string &fileName,
                   const Options &options, std::string &error) {
  dmg::Image image;

  if (!dmg::parseImage(data, image, error))
    return false;

  signature::EmbeddedSignature old;
  bool useOld = false;

  if (image.signatureSize) {
    std::string oldError;
    useOld = dmg::readDiskImageSignature(data, image, old, oldError);

    if (!options.force && !options.external &&
        !(useOld && old.isLinkerSigned())) {
      error = "is already signed";
      return false;
    }
  }

  Metadata metadata;

  if (!makeMetadata(options, useOld ? &old : nullptr,
                    deriveImageIdentifier(image, fileName, options),
                    util::Bytes(), options.forceLibraryEntitlements,
                    metadata, error))
    return false;

  // Apple's codesign picks SHA-256 for disk images whatever their content
  // (DiskImageRep::prepareForSigning()).
  Options imageOptions = options;

  if (imageOptions.hashTypes.empty())
    imageOptions.hashTypes.push_back(signature::HashTypeSHA256);

  const uint64_t pageSize = options.hasPageSize ? options.pageSize : 0;
  const std::string teamID =
      options.signer ? options.signer->getTeamID() : std::string();
  const uint32_t specialCount =
      countSpecialSlots(metadata.blobs, signature::SlotRepSpecific);
  std::vector<util::Bytes> directoryBlobs;

  for (uint8_t type : imageOptions.hashTypes) {
    signature::CodeDirectory directory;
    // A disk image has no executable segment and no runtime version.
    directory.version = getDirectoryVersion(image.dataEnd, teamID);
    directory.flags = metadata.flags;
    directory.identifier = metadata.identifier;
    directory.teamID = teamID;
    directory.hashType = type;
    directory.pageSizeLog2 = 0;

    for (uint64_t value = pageSize; value > 1; value >>= 1)
      ++directory.pageSizeLog2;

    directory.codeLimit = image.dataEnd;
    directory.specialSlots.resize(specialCount);
    directory.specialSlots[signature::SlotRepSpecific - 1] =
        signature::hashData(type, image.trailer.data(), image.trailer.size());

    for (const blob::Entry &entry : metadata.blobs)
      directory.specialSlots[entry.type - 1] =
          signature::hashData(type, entry.payload.data(), entry.payload.size());

    directory.codeSlots =
        signature::hashPages(data.data(), image.dataEnd, pageSize, type);
    directoryBlobs.push_back(directory.encode());
  }

  util::Bytes superBlob;

  util::Bytes identification;

  if (options.external)
    identification = crypto::hash(crypto::SHA1, image.trailer);

  if (!makeSignature(imageOptions, directoryBlobs, metadata.blobs, superBlob,
                     error, identification))
    return false;

  if (options.external)
    data.swap(superBlob);
  else
    data = dmg::assemble(data, image, superBlob);
  return true;
}

} // namespace sign
