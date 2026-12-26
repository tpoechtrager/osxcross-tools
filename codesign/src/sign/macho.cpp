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

#include <algorithm>
#include <utility>

#include "common/crypto/crypto.h"
#include "common/base/macho/edit.h"
#include "common/base/macho/file.h"
#include "common/base/macho/macho.h"
#include "sign/common.h"
#include "sign/exec-segment.h"
#include "sign/identifier.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/entitlements.h"

namespace sign {

namespace {

// Apple's codesign keeps this much room for the CMS signature. A larger
// one does not fit.
constexpr size_t ReservedCMSSize = 18000;
// An ad-hoc signature has only the header of an empty CMS blob, and Apple's
// codesign of macOS 27.3 reserves no more than that. macOS 26.0 reserved
// ReservedCMSSize here as well.
constexpr size_t AdHocCMSSize = 8;

util::Bytes getSlice(const util::Bytes &data, const macho::Slice &slice) {
  return util::Bytes(data.begin() + static_cast<ptrdiff_t>(slice.offset),
                     data.begin() +
                         static_cast<ptrdiff_t>(slice.offset + slice.size));
}

util::Bytes getInfoPlistSection(const uint8_t *slice,
                                const macho::Image &image) {
  return util::Bytes(slice + image.infoPlistOffset,
                     slice + image.infoPlistOffset + image.infoPlistSize);
}

bool isSignable(uint32_t fileType) {
  return fileType == macho::FileTypeExecute ||
         fileType == macho::FileTypeDylib ||
         fileType == macho::FileTypeDylinker ||
         fileType == macho::FileTypeBundle ||
         fileType == macho::FileTypeKextBundle ||
         fileType == macho::FileTypeFileset;
}

util::Bytes identifySlice(const uint8_t *slice, const macho::Image &image) {
  if (image.hasUUID) {
    util::Bytes id = util::toBytes("UUID");
    id.insert(id.end(), image.uuid, image.uuid + 16);
    return id;
  }

  // Older binaries have no UUID. The hash skips the reserved word of
  // mach_header_64 and covers the common header and all load commands.
  util::Bytes header(slice, slice + 28);
  const uint8_t *commands = slice + image.headerSize;
  header.insert(header.end(), commands, commands + image.commandsSize);
  return crypto::hash(crypto::SHA1, header);
}

std::string deriveSliceIdentifier(const util::Bytes &data,
                                  std::string fileName,
                                  const Options &options,
                                  const macho::Container &container) {
  const macho::Slice &first = container.slices.front();
  const uint8_t *begin = data.data() + first.offset;
  macho::Image image;
  std::string ignored;
  util::Bytes infoPlist, identification;

  if (macho::parseImage(begin, first.size, image, ignored)) {
    infoPlist = getInfoPlistSection(begin, image);

    // Apple's codesign makes the identifier unique only for ad-hoc
    // signatures.
    if (!options.signer && (image.hasUUID || options.external))
      identification = identifySlice(begin, image);
  }

  // The Info.plist of a bundle goes before the section of the executable.
  if (!options.bundleName.empty() && options.hasInfoPlist)
    return deriveBundleIdentifier(options.bundleName, options.prefix,
                                  options.infoPlist, identification);

  if (!options.bundleName.empty())
    fileName = options.bundleName;

  return deriveIdentifier(fileName, options.prefix, infoPlist,
                          identification);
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
    if (options.external &&
        image.signatureOffset < image.headerSize + image.commandsSize) {
      error = "the signature overlaps the Mach-O header";
      return false;
    }

    if (options.external &&
        uint64_t(image.signatureOffset) + image.signatureSize != slice.size()) {
      error = "data after the embedded signature";
      return false;
    }

    std::string oldError;
    const bool readable =
        signature::readEmbeddedSignature(slice, image, old, oldError);

    if (!options.external && !options.force &&
        !(readable && old.isLinkerSigned())) {
      error = "is already signed";
      return false;
    }

    useOld = readable && !old.isLinkerSigned();
  }

  const signature::CodeDirectory *oldDirectory =
      useOld ? &old.getPrimary() : nullptr;

  // Apple's codesign puts entitlements only into executables, and ignores
  // them for libraries and bundles unless it is told otherwise.
  const bool takesEntitlements = image.fileType == macho::FileTypeExecute ||
                                 options.forceLibraryEntitlements;
  Metadata metadata;

  // Info.plist and CodeResources are hashed into slots 1 and 3, but are
  // not part of the signature.
  const bool hasInfoPlist = options.hasInfoPlist || image.infoPlistSize;
  const util::Bytes infoPlist = options.hasInfoPlist
                                    ? options.infoPlist
                                    : getInfoPlistSection(slice.data(), image);

  if (!makeMetadata(options, useOld ? &old : nullptr, derivedIdentifier,
                    infoPlist, takesEntitlements, metadata, error))
    return false;

  const std::string &identifier = metadata.identifier;
  const uint32_t flags = metadata.flags;

  if ((flags & signature::FlagLibraryValidation) &&
      image.cpuType == macho::CPUTypeX86) {
    error = "library validation flag cannot be used with an i386 binary";
    return false;
  }

  uint32_t runtime = 0;

  if (flags & signature::FlagRuntime) {
    // A preserved version wins over --runtime-version, as on macOS 26.
    if (oldDirectory && (options.preserve & PreserveRuntime) &&
        oldDirectory->runtime)
      runtime = oldDirectory->runtime;
    else if (options.hasRuntimeVersion)
      runtime = options.runtimeVersion;
    else if (!image.buildVersions.empty())
      runtime = image.buildVersions.front().sdk;
  }

  const std::vector<uint8_t> &hashTypes = options.hashTypes;
  const uint64_t pageSize =
      options.hasPageSize ? options.pageSize : getDefaultPageSize(image);
  const std::string teamID =
      options.signer ? options.signer->getTeamID() : std::string();

  uint64_t execSegFlags = image.fileType == macho::FileTypeExecute
                             ? signature::ExecSegMainBinary
                             : 0;

  for (const blob::Entry &entry : metadata.blobs) {
    if (entry.type == signature::SlotEntitlements)
      execSegFlags |= getExecSegFlags(
          std::string(entry.payload.begin() + 8, entry.payload.end()));
  }

  const uint32_t specialCount = countSpecialSlots(
      metadata.blobs, options.hasResources ? signature::SlotResources
                      : hasInfoPlist       ? signature::SlotInfo
                                           : 0);
  // Apple's codesign (macOS 26.0) writes version 0x20100, without the
  // executable segment, for ad-hoc signatures of slices that have no
  // version command, on every CPU. Old PowerPC files are such slices.
  const bool legacy = image.buildVersions.empty() && teamID.empty();
  const uint32_t version = flags & signature::FlagRuntime
                               ? signature::VersionRuntime
                           : legacy ? signature::VersionScatter
                                    : signature::VersionExecSegment;

  util::Bytes work;
  uint64_t limit = image.hasSignature ? image.signatureOffset : slice.size();
  size_t size = 0;

  if (!options.external) {
    uint32_t offset = 0;

    if (!macho::getSignatureOffset(slice, image, offset, error))
      return false;

    const uint64_t codeSlots =
        pageSize ? (uint64_t(offset) + pageSize - 1) / pageSize : 1;
    // The space that Apple's codesign reserves, which the signed pages
    // cover through LC_CODE_SIGNATURE and __LINKEDIT: it counts every
    // CodeDirectory with the 96-byte header of version 0x20500, also for
    // older versions.
    size = 12 + 8 * (metadata.blobs.size() + hashTypes.size() + 1);

    for (uint8_t type : hashTypes)
      size += 96 + identifier.size() + 1 +
              (teamID.empty() ? 0 : teamID.size() + 1) +
              (specialCount + codeSlots) * signature::getHashSize(type);

    for (const blob::Entry &entry : metadata.blobs)
      size += entry.payload.size();

    size = util::alignUp(
        size + (options.signer ? ReservedCMSSize : AdHocCMSSize), 16);

    // Allocate the final size once. reserveSignature() then does not grow
    // the buffer.
    work.reserve(uint64_t(offset) + size);
    work.assign(slice.begin(), slice.end());

    if (!macho::reserveSignature(work, static_cast<uint32_t>(size), offset,
                                 error))
      return false;

    limit = offset;
  }

  const util::Bytes &code = options.external ? slice : work;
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

    directory.codeLimit = limit;
    directory.execSegBase = text ? text->fileOffset : 0;
    directory.execSegLimit = text ? text->fileSize : 0;
    directory.execSegFlags = execSegFlags;
    directory.runtime = runtime;
    directory.specialSlots.resize(specialCount);

    if (hasInfoPlist)
      directory.specialSlots[signature::SlotInfo - 1] =
          signature::hashData(type, infoPlist.data(), infoPlist.size());

    if (options.hasResources)
      directory.specialSlots[signature::SlotResources - 1] =
          signature::hashData(type, options.resources.data(),
                              options.resources.size());

    for (const blob::Entry &entry : metadata.blobs)
      directory.specialSlots[entry.type - 1] =
          signature::hashData(type, entry.payload.data(), entry.payload.size());

    directory.codeSlots =
        signature::hashPages(code.data(), limit, pageSize, type);
    directoryBlobs.push_back(directory.encode());
  }

  util::Bytes superBlob;

  if (options.external) {
    const util::Bytes id = identifySlice(slice.data(), image);
    return makeSignature(options, directoryBlobs, metadata.blobs, slice,
                         error, id);
  }

  if (!makeSignature(options, directoryBlobs, metadata.blobs, superBlob,
                     error))
    return false;

  if (superBlob.size() > size) {
    error = "the CMS signature is larger than the space for it";
    return false;
  }

  std::copy(superBlob.begin(), superBlob.end(),
            work.begin() + static_cast<ptrdiff_t>(limit));
  slice.swap(work);
  return true;
}

bool checkSizes(const macho::Container &container,
                const std::vector<util::Bytes> &slices, uint64_t limit,
                std::string &error) {
  std::vector<uint64_t> sizes;

  for (const util::Bytes &slice : slices)
    sizes.push_back(slice.size());

  return macho::checkSliceSizes(container, sizes, error, limit);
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

      if (!macho::parseImage(data.data() + entry.offset, entry.size, image,
                             ignored))
        continue;

      // Without a version command, Apple's codesign adds SHA-1, too.
      if (image.buildVersions.empty()) {
        sha1 = true;
        continue;
      }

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
      image.cpuType != macho::CPUTypeARM6432)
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

    slices.push_back(std::move(slice));
  }

  if (!options.external) {
    if (!checkSizes(container, slices, options.universalLimit, error))
      return false;

    data = macho::assemble(container, std::move(slices));
    return true;
  }

  // Slot zero holds the components shared by all architectures.
  std::vector<blob::Entry> shared, entries;

  if (options.hasResources)
    shared.push_back({signature::SlotResources,
                      blob::make(blob::MagicBlobWrapper,
                                 options.resources)});

  entries.push_back(
      {0, blob::makeSuperBlob(blob::MagicEmbeddedSignature, shared)});

  for (size_t i : macho::getSliceOrder(container, /*nativeFirst=*/false)) {
    const uint32_t cpu = container.slices[i].cpuType;

    if (blob::find(entries, cpu)) {
      error = "duplicate CPU type in detached signature";
      return false;
    }

    entries.push_back({cpu, std::move(slices[i])});
  }

  data = blob::makeSuperBlob(blob::MagicDetachedSignature, entries);
  return true;
}

bool removeMachOSignature(util::Bytes &data, std::string &error,
                          uint64_t universalLimit) {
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

    slices.push_back(std::move(slice));
  }

  if (!checkSizes(container, slices, universalLimit, error))
    return false;

  data = macho::assemble(container, std::move(slices));
  return true;
}

} // namespace sign
