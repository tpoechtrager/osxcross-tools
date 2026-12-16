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

#include "sign/common.h"

#include "signature/code-directory.h"
#include "signature/entitlements.h"

namespace sign {

namespace {

bool makeEntitlementBlobs(const std::string &entitlements,
                          std::vector<signature::BlobEntry> &blobs,
                          std::string &error) {
  // A complete blob, as codesign -d --entitlements :- writes it with
  // older versions, is accepted, too.
  std::string xml = entitlements;
  const util::Bytes bytes = util::toBytes(entitlements);

  if (signature::getBlobMagic(bytes) == signature::MagicEntitlements &&
      util::readBE32(bytes.data() + 4) == bytes.size())
    xml = entitlements.substr(8);

  util::Bytes der;

  if (!signature::encodeEntitlements(xml, der, error))
    return false;

  blobs.push_back({signature::SlotEntitlements,
                   signature::makeBlob(signature::MagicEntitlements,
                                       util::toBytes(xml))});
  blobs.push_back({signature::SlotDEREntitlements,
                   signature::makeBlob(signature::MagicDEREntitlements, der)});
  return true;
}

} // unnamed namespace

bool makeMetadata(const Options &options,
                  const signature::EmbeddedSignature *old,
                  const std::string &derivedIdentifier,
                  bool takesEntitlements, Metadata &metadata,
                  std::string &error) {
  const signature::CodeDirectory *oldDirectory =
      old ? &old->getPrimary() : nullptr;

  metadata.identifier = options.identifier;

  if (metadata.identifier.empty() && oldDirectory &&
      (options.preserve & PreserveIdentifier))
    metadata.identifier = oldDirectory->identifier;

  if (metadata.identifier.empty())
    metadata.identifier = derivedIdentifier;

  metadata.flags = 0;

  if (options.hasFlags)
    metadata.flags = options.flags;
  else if (oldDirectory && (options.preserve & PreserveFlags))
    metadata.flags = oldDirectory->flags;

  metadata.flags &= ~(signature::FlagAdhoc | signature::FlagLinkerSigned);

  if (!options.signer)
    metadata.flags |= signature::FlagAdhoc;

  util::Bytes requirements;

  if (options.hasRequirements)
    requirements = options.requirements;
  else if (old && (options.preserve & PreserveRequirements) &&
           old->findBlob(signature::SlotRequirements))
    requirements = old->findBlob(signature::SlotRequirements)->blob;
  else if (options.signer)
    requirements =
        options.signer->getDesignatedRequirement(metadata.identifier);
  else
    requirements = signature::makeBlob(signature::MagicRequirements,
                                       util::Bytes(4, 0));

  metadata.blobs.clear();
  metadata.blobs.push_back({signature::SlotRequirements, requirements});

  if (takesEntitlements && options.hasEntitlements) {
    if (!makeEntitlementBlobs(options.entitlements, metadata.blobs, error))
      return false;
  } else if (takesEntitlements && old &&
             (options.preserve & PreserveEntitlements)) {
    for (uint32_t slot :
         {signature::SlotEntitlements, signature::SlotDEREntitlements}) {
      if (const signature::BlobEntry *entry = old->findBlob(slot))
        metadata.blobs.push_back(*entry);
    }
  }

  // An explicit launch constraint replaces the whole launch group.
  const bool keepLaunch = (options.preserve & PreserveLaunch) &&
                          options.constraints[0].empty() &&
                          options.constraints[1].empty() &&
                          options.constraints[2].empty();

  for (uint32_t slot = signature::SlotLaunchConstraintSelf;
       slot <= signature::SlotLibraryConstraint; ++slot) {
    const util::Bytes &der =
        options.constraints[slot - signature::SlotLaunchConstraintSelf];
    const bool keep = slot == signature::SlotLibraryConstraint
                          ? (options.preserve & PreserveLibrary) != 0
                          : keepLaunch;

    if (!der.empty()) {
      metadata.blobs.push_back(
          {slot, signature::makeBlob(signature::MagicLaunchConstraint, der)});
    } else if (old && keep) {
      if (const signature::BlobEntry *entry = old->findBlob(slot))
        metadata.blobs.push_back(*entry);
    }
  }

  return true;
}

uint32_t countSpecialSlots(const std::vector<signature::BlobEntry> &blobs,
                           uint32_t lowest) {
  uint32_t count = lowest;

  for (const signature::BlobEntry &entry : blobs) {
    if (entry.slot > count)
      count = entry.slot;
  }

  return count;
}

bool makeSignature(const Options &options,
                   const std::vector<util::Bytes> &directoryBlobs,
                   const std::vector<signature::BlobEntry> &blobs,
                   util::Bytes &superBlob, std::string &error,
                   const util::Bytes &identification) {
  util::Bytes cms;

  if (options.signer &&
      !options.signer->sign(directoryBlobs, options.hashTypes, cms, error))
    return false;

  std::vector<signature::BlobEntry> entries;
  entries.push_back({signature::SlotCodeDirectory, directoryBlobs[0]});
  entries.insert(entries.end(), blobs.begin(), blobs.end());

  for (size_t i = 1; i < directoryBlobs.size(); ++i)
    entries.push_back(
        {static_cast<uint32_t>(signature::SlotAlternateCodeDirectories + i -
                               1),
         directoryBlobs[i]});

  entries.push_back({signature::SlotSignature,
                     signature::makeBlob(signature::MagicBlobWrapper, cms)});
  if (options.external) {
    entries.push_back(
        {signature::SlotIdentification,
         signature::makeBlob(signature::MagicBlobWrapper, identification)});
  }

  superBlob =
      signature::makeSuperBlob(signature::MagicEmbeddedSignature, entries);
  return true;
}

} // namespace sign
