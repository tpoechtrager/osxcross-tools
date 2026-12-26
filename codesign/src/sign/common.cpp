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

#include <algorithm>
#include <vector>

#include "common/codesign/requirements/requirements.h"
#include "common/codesign/signature/info-plist.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/entitlements.h"
#include "policy/names.h"

namespace sign {

namespace {

bool makeEntitlementBlobs(const std::string &entitlements, bool preserved,
                          std::vector<blob::Entry> &blobs,
                          std::string &error) {
  // A complete blob, as codesign -d --entitlements :- writes it with
  // older versions, is accepted, too.
  std::string xml = entitlements;
  const util::Bytes bytes = util::toBytes(entitlements);

  if (blob::getMagic(bytes) == blob::MagicEntitlements &&
      util::readBE32(bytes.data() + 4) == bytes.size())
    xml = entitlements.substr(8);

  util::Bytes der;

  if (!signature::encodeEntitlements(xml, der, error, preserved))
    return false;

  blobs.push_back({signature::SlotEntitlements,
                   blob::make(blob::MagicEntitlements,
                              util::toBytes(xml))});
  blobs.push_back({signature::SlotDEREntitlements,
                   blob::make(blob::MagicDEREntitlements, der)});
  return true;
}

// The verification checks only the hash of the set of an old signature.
bool isValidSet(const util::Bytes &set) {
  std::vector<blob::Entry> entries;
  std::string text, ignored;
  return requirements::parseSet(set, entries, ignored) &&
         requirements::decompile(set, text, ignored);
}

// As Apple's codesign, a signature with a certificate has the designated
// requirement of the signer unless the given or preserved set names one.
bool addDesignatedRequirement(const Signer &signer,
                              const std::string &identifier,
                              util::Bytes &set, std::string &error) {
  std::vector<blob::Entry> entries, own;

  if (!requirements::parseSet(set, entries, error))
    return false;

  for (const blob::Entry &entry : entries) {
    if (entry.type == requirements::TypeDesignated)
      return true;
  }

  util::Bytes designated;

  if (!signer.getDesignatedRequirement(identifier, designated, error) ||
      !requirements::parseSet(designated, own, error))
    return false;

  if (own.empty())
    return true;

  entries.insert(entries.end(), own.begin(), own.end());
  std::sort(entries.begin(), entries.end(),
            [](const blob::Entry &a, const blob::Entry &b) {
              return a.type < b.type;
            });
  set = blob::makeSuperBlob(blob::MagicRequirements, entries);
  return true;
}

} // unnamed namespace

bool makeMetadata(const Options &options,
                  const signature::EmbeddedSignature *old,
                  const std::string &derivedIdentifier,
                  const util::Bytes &infoPlist, bool takesEntitlements,
                  Metadata &metadata,
                  std::string &error) {
  // As Apple's codesign, nothing of a linker's signature is preserved.
  if (old && old->isLinkerSigned())
    old = nullptr;

  const signature::CodeDirectory *oldDirectory =
      old ? &old->getPrimary() : nullptr;

  metadata.identifier = options.identifier;

  if (metadata.identifier.empty() && oldDirectory &&
      (options.preserve & PreserveIdentifier))
    metadata.identifier = oldDirectory->identifier;

  if (metadata.identifier.empty())
    metadata.identifier = derivedIdentifier;

  metadata.flags = 0;
  plist::Value info, declared;

  if (!infoPlist.empty() &&
      signature::parseInfoPlistSection(infoPlist, info))
    declared = info["CSFlags"];

  // The order of Apple's codesign on macOS 26: -o, CSFlags, the old flags.
  if (options.hasFlags) {
    metadata.flags = options.flags;
  } else if (declared.type != plist::Value::NONE) {
    if (!policy::parseInfoPlistFlags(declared, metadata.flags)) {
      error = "invalid or inappropriate API flag(s) specified";
      return false;
    }
  } else if (oldDirectory) {
    if (options.preserve & PreserveFlags)
      metadata.flags = oldDirectory->flags;

    if (options.preserve & PreserveRuntime)
      metadata.flags |= oldDirectory->flags & signature::FlagRuntime;
  }

  // linker-signed stays when -o or CSFlags ask for it.
  metadata.flags &= ~signature::FlagAdhoc;

  if (!options.signer)
    metadata.flags |= signature::FlagAdhoc;

  util::Bytes requirements;

  if (options.hasRequirements) {
    if (!options.requirements(metadata.identifier, requirements, error))
      return false;
  } else if (old && (options.preserve & PreserveRequirements) &&
             blob::find(old->blobs, signature::SlotRequirements)) {
    requirements = blob::find(old->blobs, signature::SlotRequirements)->payload;

    if (!isValidSet(requirements)) {
      error = "invalid or corrupted code requirement(s)";
      return false;
    }
  } else if (!options.signer) {
    requirements =
        blob::make(blob::MagicRequirements, util::Bytes(4, 0));
  } else if (!options.signer->getDesignatedRequirement(metadata.identifier,
                                                       requirements, error)) {
    return false;
  }

  if (options.signer &&
      !addDesignatedRequirement(*options.signer, metadata.identifier,
                                requirements, error))
    return false;

  metadata.blobs.clear();
  metadata.blobs.push_back({signature::SlotRequirements, requirements});

  if (takesEntitlements && options.hasEntitlements) {
    if (!makeEntitlementBlobs(options.entitlements, /*preserved=*/false,
                              metadata.blobs, error))
      return false;
  } else if (takesEntitlements && old &&
             (options.preserve & PreserveEntitlements)) {
    const blob::Entry *xml =
        blob::find(old->blobs, signature::SlotEntitlements);

    // As Apple's codesign, make the DER slot from the XML slot again. Old
    // signatures have only XML.
    if (xml) {
      if (!makeEntitlementBlobs(util::toString(xml->payload),
                                /*preserved=*/true, metadata.blobs, error))
        return false;
    } else if (const blob::Entry *der = blob::find(
                   old->blobs, signature::SlotDEREntitlements)) {
      metadata.blobs.push_back(*der);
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
          {slot, blob::make(blob::MagicLaunchConstraint, der)});
    } else if (old && keep) {
      if (const blob::Entry *entry = blob::find(old->blobs, slot))
        metadata.blobs.push_back(*entry);
    }
  }

  return true;
}

uint32_t getDirectoryVersion(uint64_t codeLimit, const std::string &teamID) {
  if (codeLimit > 0xffffffffu)
    return signature::VersionCodeLimit64;

  return teamID.empty() ? signature::VersionScatter : signature::VersionTeamID;
}

uint32_t countSpecialSlots(const std::vector<blob::Entry> &blobs,
                           uint32_t lowest) {
  uint32_t count = lowest;

  for (const blob::Entry &entry : blobs) {
    if (entry.type > count)
      count = entry.type;
  }

  return count;
}

bool makeSignature(const Options &options,
                   const std::vector<util::Bytes> &directoryBlobs,
                   const std::vector<blob::Entry> &blobs,
                   util::Bytes &superBlob, std::string &error,
                   const util::Bytes &identification) {
  util::Bytes cms;

  if (options.signer &&
      !options.signer->sign(directoryBlobs, options.hashTypes, cms, error))
    return false;

  std::vector<blob::Entry> entries;
  entries.push_back({signature::SlotCodeDirectory, directoryBlobs[0]});
  entries.insert(entries.end(), blobs.begin(), blobs.end());

  for (size_t i = 1; i < directoryBlobs.size(); ++i)
    entries.push_back(
        {static_cast<uint32_t>(signature::SlotAlternateCodeDirectories + i -
                               1),
         directoryBlobs[i]});

  entries.push_back({signature::SlotSignature,
                     blob::make(blob::MagicBlobWrapper, cms)});
  if (options.external) {
    entries.push_back(
        {signature::SlotIdentification,
         blob::make(blob::MagicBlobWrapper, identification)});
  }

  superBlob =
      blob::makeSuperBlob(blob::MagicEmbeddedSignature, entries);
  return true;
}

} // namespace sign
