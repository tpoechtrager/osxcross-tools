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

#include <algorithm>

#include "common/crypto/crypto.h"
#include "dmg/dmg.h"
#include "dmg/encrypted.h"
#include "sign/common.h"
#include "sign/identifier.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/stream-hash.h"

namespace sign {

namespace {

// What identifies the image: the SHA-1 of the trailer
// (DiskImageRep::identification()), or the SHA-256 of the header of an
// encrypted image (EncDiskImageRep::identification()).
util::Bytes getIdentification(const dmg::Image &image) {
  return crypto::hash(image.encrypted ? crypto::SHA256 : crypto::SHA1,
                      image.repSpecific);
}

// The identifier without -i: the canonical name of the file. For ad-hoc
// signatures, Apple's codesign adds the identification to a name without a
// dot.
std::string deriveImageIdentifier(const dmg::Image &image,
                                  const std::string &fileName,
                                  const Options &options) {
  util::Bytes identification;

  if (!options.signer)
    identification = getIdentification(image);

  return deriveIdentifier(fileName, options.prefix, util::Bytes(),
                          identification);
}

} // unnamed namespace

bool signDiskImage(util::Bytes &data, const std::string &fileName,
                   const Options &options, std::string &error) {
  const dmg::MemorySource source(data);
  dmg::Image image;
  util::Bytes superBlob;

  if (!dmg::parseImage(source, image, error) ||
      !makeDiskImageSignature(source, image, fileName, options, superBlob,
                              error))
    return false;

  if (options.external) {
    data.swap(superBlob);
  } else if (image.encrypted) {
    util::Bytes header;

    if (!dmg::makeEncryptedHeader(source, image, superBlob, header, error))
      return false;

    std::copy(header.begin(), header.end(), data.begin());
  } else {
    data = dmg::assemble(data, image, superBlob);
  }

  return true;
}

bool makeDiskImageSignature(const dmg::Source &source, const dmg::Image &image,
                            const std::string &fileName,
                            const Options &options, util::Bytes &superBlob,
                            std::string &error) {
  signature::EmbeddedSignature old;
  bool useOld = false;

  if (image.signatureSize && !image.ticketOnly) {
    std::string oldError;
    useOld = dmg::readDiskImageSignature(source, image, old, oldError);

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
  std::vector<signature::PageRequest> requests;

  for (uint8_t type : imageOptions.hashTypes)
    requests.push_back({type, pageSize});

  const uint64_t codeStart = image.dataStart;
  const uint64_t codeLimit = image.dataEnd - image.dataStart;
  const signature::ReadFunction read = [&source, codeStart](uint64_t offset,
                                                            uint8_t *buffer,
                                                            size_t size) {
    return source.read(codeStart + offset, buffer, size);
  };
  std::vector<std::vector<util::Bytes>> codeSlots;

  if (!signature::hashPagesFrom(read, codeLimit, requests, codeSlots)) {
    error = "cannot read the file";
    return false;
  }

  for (size_t i = 0; i < imageOptions.hashTypes.size(); ++i) {
    const uint8_t type = imageOptions.hashTypes[i];
    signature::CodeDirectory directory;
    // A disk image has no executable segment and no runtime version.
    directory.version = getDirectoryVersion(codeLimit, teamID);
    directory.flags = metadata.flags;
    directory.identifier = metadata.identifier;
    directory.teamID = teamID;
    directory.hashType = type;
    directory.pageSizeLog2 = 0;

    for (uint64_t value = pageSize; value > 1; value >>= 1)
      ++directory.pageSizeLog2;

    directory.codeLimit = codeLimit;
    directory.specialSlots.resize(specialCount);
    directory.specialSlots[signature::SlotRepSpecific - 1] =
        signature::hashData(type, image.repSpecific.data(),
                            image.repSpecific.size());

    for (const blob::Entry &entry : metadata.blobs)
      directory.specialSlots[entry.type - 1] =
          signature::hashData(type, entry.payload.data(), entry.payload.size());

    directory.codeSlots = std::move(codeSlots[i]);
    directoryBlobs.push_back(directory.encode());
  }

  util::Bytes identification;

  if (options.external)
    identification = getIdentification(image);

  if (!makeSignature(imageOptions, directoryBlobs, metadata.blobs, superBlob,
                     error, identification))
    return false;

  // The header of an encrypted image has a fixed size. Checked here, before
  // anything is written.
  if (image.encrypted && !options.external &&
      !dmg::fitsEncryptedImage(image, superBlob.size())) {
    error = dmg::SignatureTooLarge;
    return false;
  }

  return true;
}

} // namespace sign
