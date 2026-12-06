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

#include "sign/macho.h"

#include "macho/edit.h"
#include "macho/file.h"
#include "macho/macho.h"
#include "sign/identifier.h"
#include "signature/blob.h"
#include "signature/code-directory.h"
#include "signature/embedded.h"
#include "signature/entitlements.h"

namespace sign {

namespace {

// Apple's codesign keeps this much room for the CMS signature. A larger
// one does not fit.
constexpr size_t ReservedCMSSize = 18000;

util::Bytes getSlice(const util::Bytes &data, const macho::Slice &slice) {
  return util::Bytes(data.begin() + static_cast<ptrdiff_t>(slice.offset),
                     data.begin() +
                         static_cast<ptrdiff_t>(slice.offset + slice.size));
}

util::Bytes getInfoPlistSection(const util::Bytes &slice,
                                const macho::Image &image) {
  return util::Bytes(
      slice.begin() + static_cast<ptrdiff_t>(image.infoPlistOffset),
      slice.begin() +
          static_cast<ptrdiff_t>(image.infoPlistOffset + image.infoPlistSize));
}

bool isSignable(uint32_t fileType) {
  return fileType == macho::FileTypeExecute ||
         fileType == macho::FileTypeDylib ||
         fileType == macho::FileTypeDylinker ||
         fileType == macho::FileTypeBundle ||
         fileType == macho::FileTypeKextBundle ||
         fileType == macho::FileTypeFileset;
}

// The blobs of the signature besides the CodeDirectories and the CMS
// signature, in the order of their slots.
struct SpecialBlobs {
  std::vector<signature::BlobEntry> blobs;
  util::Bytes infoPlist; // hashed into slot 1, not part of the signature
  util::Bytes resources; // hashed into slot 3
  bool hasInfoPlist;
  bool hasResources;
};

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

// The number of special slots: the highest slot that has a hash.
uint32_t countSpecialSlots(const SpecialBlobs &special) {
  uint32_t count = special.hasResources ? signature::SlotResources
                   : special.hasInfoPlist ? signature::SlotInfo
                                          : 0;

  for (const signature::BlobEntry &entry : special.blobs) {
    if (entry.slot > count)
      count = entry.slot;
  }

  return count;
}

std::string deriveSliceIdentifier(const util::Bytes &data,
                                  const std::string &fileName,
                                  const Options &options,
                                  const macho::Container &container) {
  const util::Bytes first = getSlice(data, container.slices.front());
  macho::Image image;
  std::string ignored;
  util::Bytes infoPlist, uuid;

  if (macho::parseImage(first, image, ignored)) {
    infoPlist = getInfoPlistSection(first, image);

    // Apple's codesign makes the identifier unique only for ad-hoc
    // signatures.
    if (image.hasUUID && !options.signer)
      uuid.assign(image.uuid, image.uuid + 16);
  }

  return deriveIdentifier(fileName, options.prefix, infoPlist, uuid);
}

bool signSlice(util::Bytes &slice, const std::string &derivedIdentifier,
               const Options &options, std::string &error) {
  macho::Image image;

  if (!macho::parseImage(slice, image, error))
    return false;

  if (!isSignable(image.fileType)) {
    error = "only executables, libraries and bundles can be signed";
    return false;
  }

  // The old signature, if there is one that may be used.
  signature::EmbeddedSignature old;
  bool useOld = false;

  if (image.hasSignature) {
    std::string oldError;
    const bool readable =
        signature::readEmbeddedSignature(slice, image, old, oldError);

    if (!options.force && !(readable && old.isLinkerSigned())) {
      error = "is already signed";
      return false;
    }

    useOld = readable && !old.isLinkerSigned();
  }

  const signature::CodeDirectory *oldDirectory =
      useOld ? &old.getPrimary() : nullptr;

  std::string identifier = options.identifier;

  if (identifier.empty() && oldDirectory &&
      (options.preserve & PreserveIdentifier))
    identifier = oldDirectory->identifier;

  if (identifier.empty())
    identifier = derivedIdentifier;

  uint32_t flags = 0;

  if (options.hasFlags)
    flags = options.flags;
  else if (oldDirectory && (options.preserve & PreserveFlags))
    flags = oldDirectory->flags;

  flags &= ~(signature::FlagAdhoc | signature::FlagLinkerSigned);

  if (!options.signer)
    flags |= signature::FlagAdhoc;

  uint32_t runtime = 0;

  if (flags & signature::FlagRuntime) {
    if (options.hasRuntimeVersion)
      runtime = options.runtimeVersion;
    else if (oldDirectory && (options.preserve & PreserveRuntime) &&
             oldDirectory->runtime)
      runtime = oldDirectory->runtime;
    else if (!image.buildVersions.empty())
      runtime = image.buildVersions.front().sdk;
  }

  // The blobs in the special slots.
  SpecialBlobs special;
  special.hasInfoPlist = options.hasInfoPlist || image.infoPlistSize;
  special.infoPlist = options.hasInfoPlist ? options.infoPlist
                                           : getInfoPlistSection(slice, image);
  special.hasResources = options.hasResources;
  special.resources = options.resources;

  util::Bytes requirements;

  if (options.hasRequirements)
    requirements = options.requirements;
  else if (oldDirectory && (options.preserve & PreserveRequirements) &&
           old.findBlob(signature::SlotRequirements))
    requirements = old.findBlob(signature::SlotRequirements)->blob;
  else if (options.signer)
    requirements = options.signer->getDesignatedRequirement(identifier);
  else
    requirements = signature::makeBlob(signature::MagicRequirements,
                                       util::Bytes(4, 0));

  special.blobs.push_back({signature::SlotRequirements, requirements});

  // Apple's codesign puts entitlements only into executables, and ignores
  // them for libraries and bundles unless it is told otherwise.
  const bool takesEntitlements = image.fileType == macho::FileTypeExecute ||
                                 options.forceLibraryEntitlements;

  if (takesEntitlements && options.hasEntitlements) {
    if (!makeEntitlementBlobs(options.entitlements, special.blobs, error))
      return false;
  } else if (takesEntitlements && oldDirectory &&
             (options.preserve & PreserveEntitlements)) {
    for (uint32_t slot :
         {signature::SlotEntitlements, signature::SlotDEREntitlements}) {
      if (const signature::BlobEntry *entry = old.findBlob(slot))
        special.blobs.push_back(*entry);
    }
  }

  const std::vector<uint8_t> &hashTypes = options.hashTypes;
  const uint64_t pageSize =
      options.hasPageSize ? options.pageSize : getDefaultPageSize(image);
  const std::string teamID =
      options.signer ? options.signer->getTeamID() : std::string();

  uint64_t execSegFlags = image.fileType == macho::FileTypeExecute
                             ? signature::ExecSegMainBinary
                             : 0;

  for (const signature::BlobEntry &entry : special.blobs) {
    if (entry.slot == signature::SlotEntitlements)
      execSegFlags |= signature::getExecSegFlags(
          std::string(entry.blob.begin() + 8, entry.blob.end()));
  }

  // The place of the signature does not depend on its size.
  util::Bytes work = slice;
  uint32_t offset = 0;

  if (!macho::reserveSignature(work, 0, offset, error))
    return false;

  const uint32_t specialCount = countSpecialSlots(special);
  const uint64_t codeSlots =
      pageSize ? (uint64_t(offset) + pageSize - 1) / pageSize : 1;
  const uint32_t version = flags & signature::FlagRuntime
                               ? signature::VersionRuntime
                               : signature::VersionExecSegment;

  // The space that Apple's codesign reserves, which the signed pages
  // cover through LC_CODE_SIGNATURE and __LINKEDIT: it counts every
  // CodeDirectory with the 96-byte header of version 0x20500 and the CMS
  // signature as ReservedCMSSize bytes, ad hoc or not.
  size_t size = 12 + 8 * (special.blobs.size() + hashTypes.size() + 1);

  for (uint8_t type : hashTypes)
    size += 96 + identifier.size() + 1 +
            (teamID.empty() ? 0 : teamID.size() + 1) +
            (specialCount + codeSlots) * signature::getHashSize(type);

  for (const signature::BlobEntry &entry : special.blobs)
    size += entry.blob.size();

  size = util::alignUp(size + ReservedCMSSize, 16);

  work = slice;

  if (!macho::reserveSignature(work, static_cast<uint32_t>(size), offset,
                               error))
    return false;

  // The hashes cover everything before the signature, including the load
  // commands that now point to it.
  const macho::Segment *text = image.findSegment("__TEXT");
  std::vector<util::Bytes> directoryBlobs;

  for (uint8_t type : hashTypes) {
    signature::CodeDirectory directory;
    directory.version = version;
    directory.flags = flags;
    directory.identifier = identifier;
    directory.teamID = teamID;
    directory.hashType = type;
    directory.pageSizeLog2 = 0;

    for (uint64_t value = pageSize; value > 1; value >>= 1)
      ++directory.pageSizeLog2;

    directory.codeLimit = offset;
    directory.execSegBase = text ? text->fileOffset : 0;
    directory.execSegLimit = text ? text->fileSize : 0;
    directory.execSegFlags = execSegFlags;
    directory.runtime = runtime;
    directory.specialSlots.resize(specialCount);

    if (special.hasInfoPlist)
      directory.specialSlots[signature::SlotInfo - 1] = signature::hashData(
          type, special.infoPlist.data(), special.infoPlist.size());

    if (special.hasResources)
      directory.specialSlots[signature::SlotResources - 1] =
          signature::hashData(type, special.resources.data(),
                              special.resources.size());

    for (const signature::BlobEntry &entry : special.blobs)
      directory.specialSlots[entry.slot - 1] =
          signature::hashData(type, entry.blob.data(), entry.blob.size());

    directory.codeSlots =
        signature::hashPages(work.data(), offset, pageSize, type);
    directoryBlobs.push_back(directory.encode());
  }

  util::Bytes cms;

  if (options.signer &&
      !options.signer->sign(directoryBlobs, hashTypes, cms, error))
    return false;

  std::vector<signature::BlobEntry> entries;
  entries.push_back({signature::SlotCodeDirectory, directoryBlobs[0]});
  entries.insert(entries.end(), special.blobs.begin(), special.blobs.end());

  for (size_t i = 1; i < directoryBlobs.size(); ++i)
    entries.push_back(
        {static_cast<uint32_t>(signature::SlotAlternateCodeDirectories + i -
                               1),
         directoryBlobs[i]});

  entries.push_back({signature::SlotSignature,
                     signature::makeBlob(signature::MagicBlobWrapper, cms)});
  const util::Bytes superBlob =
      signature::makeSuperBlob(signature::MagicEmbeddedSignature, entries);

  if (superBlob.size() > size) {
    error = "the CMS signature is larger than the space for it";
    return false;
  }

  std::copy(superBlob.begin(), superBlob.end(), work.begin() + offset);
  slice.swap(work);
  return true;
}

} // unnamed namespace

std::vector<uint8_t> getDefaultHashTypes(const util::Bytes &data) {
  std::vector<uint8_t> types;
  macho::Container container;
  std::string ignored;
  bool sha1 = false;

  if (macho::parseContainer(data, container, ignored)) {
    for (const macho::Slice &entry : container.slices) {
      macho::Image image;

      if (!macho::parseImage(getSlice(data, entry), image, ignored) ||
          image.buildVersions.empty())
        continue;

      const macho::BuildVersion &version = image.buildVersions.front();

      switch (version.platform) {
      case macho::PlatformMacOS:
        sha1 = sha1 || version.minOS < 0x000a0b04; // 10.11.4
        break;
      case macho::PlatformIOS:
      case macho::PlatformTVOS:
        sha1 = sha1 || version.minOS < 0x000b0000; // 11.0
        break;
      case macho::PlatformWatchOS:
        sha1 = sha1 || version.minOS < 0x000c0000; // 12.0
        break;
      default:
        break;
      }
    }
  }

  if (sha1)
    types.push_back(signature::HashTypeSHA1);

  types.push_back(signature::HashTypeSHA256);
  return types;
}

uint32_t getDefaultPageSize(const macho::Image &image) {
  if (image.cpuType != macho::CPUTypeARM64 &&
      image.cpuType != macho::CPUTypeARM64_32)
    return 0x1000;

  const uint32_t minOS =
      image.buildVersions.empty() ? 0 : image.buildVersions.front().minOS;

  switch (image.getPlatform()) {
  case macho::PlatformTVOS:
    return 0x1000;
  case macho::PlatformIOS:
    return minOS < 0x00100000 ? 0x1000 : 0x4000; // 16.0
  case macho::PlatformWatchOS:
    return minOS < 0x00090000 ? 0x1000 : 0x4000; // 9.0
  default:
    return 0x4000;
  }
}

bool getMachOIdentifier(const util::Bytes &data, const std::string &fileName,
                        const Options &options, std::string &identifier,
                        std::string &error) {
  macho::Container container;

  if (!macho::parseContainer(data, container, error))
    return false;

  identifier = options.identifier.empty()
                   ? deriveSliceIdentifier(data, fileName, options, container)
                   : options.identifier;
  return true;
}

bool signMachO(util::Bytes &data, const std::string &fileName,
               const Options &options, std::string &error) {
  macho::Container container;

  if (!macho::parseContainer(data, container, error))
    return false;

  const std::string identifier =
      deriveSliceIdentifier(data, fileName, options, container);
  Options sliceOptions = options;

  if (sliceOptions.hashTypes.empty())
    sliceOptions.hashTypes = getDefaultHashTypes(data);

  std::vector<util::Bytes> slices;

  for (const macho::Slice &entry : container.slices) {
    util::Bytes slice = getSlice(data, entry);

    if (!signSlice(slice, identifier, sliceOptions, error)) {
      if (container.fat)
        error = "architecture " +
                macho::getArchName(entry.cpuType, entry.cpuSubtype) + ": " +
                error;

      return false;
    }

    slices.push_back(slice);
  }

  data = macho::assemble(container, slices);
  return true;
}

bool removeMachOSignature(util::Bytes &data, std::string &error) {
  macho::Container container;

  if (!macho::parseContainer(data, container, error))
    return false;

  std::vector<util::Bytes> slices;

  for (const macho::Slice &entry : container.slices) {
    util::Bytes slice = getSlice(data, entry);
    macho::Image image;

    if (!macho::parseImage(slice, image, error))
      return false;

    if (image.hasSignature && !macho::removeSignature(slice, error))
      return false;

    slices.push_back(slice);
  }

  data = macho::assemble(container, slices);
  return true;
}

} // namespace sign
