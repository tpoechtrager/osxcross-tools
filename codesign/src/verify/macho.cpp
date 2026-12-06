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

#include "verify/macho.h"

#include "macho/file.h"
#include "macho/image.h"
#include "macho/macho.h"
#include "signature/blob.h"
#include "signature/code-directory.h"

namespace verify {

namespace {

bool fail(Result &result, Status status, const std::string &detail) {
  result.status = status;
  result.detail = detail;
  return false;
}

bool checkDirectory(const util::Bytes &slice, const macho::Image &image,
                    const signature::EmbeddedSignature &embedded,
                    const signature::CodeDirectory &directory,
                    const Options &options, Result &result) {
  const uint8_t type = directory.hashType;
  const size_t hashSize = directory.getHashSize();

  if (signature::getHashAlgorithm(type) == crypto::UNKNOWN_HASH_ALGORITHM)
    return fail(result, INVALID, "unsupported hash type");

  // The signature covers everything before it.
  if (directory.codeLimit != image.signatureOffset)
    return fail(result, INVALID, "the code limit is not the start of the "
                                 "signature");

  const uint64_t pageSize = directory.getPageSize();
  const uint64_t pages =
      pageSize ? (directory.codeLimit + pageSize - 1) / pageSize : 1;

  if (directory.codeSlots.size() != pages)
    return fail(result, INVALID, "the number of page hashes is wrong");

  const std::vector<util::Bytes> hashes =
      signature::hashPages(slice.data(), directory.codeLimit, pageSize, type);

  for (size_t i = 0; i < hashes.size(); ++i) {
    if (hashes[i] != directory.codeSlots[i])
      return fail(result, INVALID,
                  "page " + std::to_string(i) + " has been modified");
  }

  const util::Bytes zero(hashSize, 0);

  for (uint32_t slot = 1; slot <= directory.specialSlots.size(); ++slot) {
    const util::Bytes &stored = directory.specialSlots[slot - 1];
    const signature::BlobEntry *blob = embedded.findBlob(slot);
    util::Bytes actual;

    if (blob) {
      actual = signature::hashData(type, blob->blob.data(), blob->blob.size());
    } else if (slot == signature::SlotInfo) {
      if (stored == zero)
        continue;

      util::Bytes info = options.infoPlist;

      if (!options.hasInfoPlist)
        info.assign(slice.begin() + static_cast<ptrdiff_t>(
                                        image.infoPlistOffset),
                    slice.begin() +
                        static_cast<ptrdiff_t>(image.infoPlistOffset +
                                               image.infoPlistSize));

      if (!options.hasInfoPlist && !image.infoPlistSize)
        return fail(result, INVALID, "Info.plist is bound but missing");

      actual = signature::hashData(type, info.data(), info.size());
    } else if (slot == signature::SlotResources) {
      if (stored == zero)
        continue;

      if (!options.hasResources)
        return fail(result, INVALID, "code has no resources but signature "
                                     "indicates they must be present");

      actual = signature::hashData(type, options.resources.data(),
                                   options.resources.size());
    } else if (stored == zero) {
      continue;
    } else {
      return fail(result, INVALID, "the blob of special slot " +
                                       std::to_string(slot) + " is missing");
    }

    if (actual != stored)
      return fail(result, INVALID, "special slot " + std::to_string(slot) +
                                       " has been modified");
  }

  // A blob in a special slot must be covered by the CodeDirectory.
  for (const signature::BlobEntry &entry : embedded.blobs) {
    if (entry.slot > directory.specialSlots.size() &&
        entry.slot < signature::SlotAlternateCodeDirectories)
      return fail(result, INVALID, "the blob of special slot " +
                                       std::to_string(entry.slot) +
                                       " is not covered");
  }

  return true;
}

bool checkSlice(const util::Bytes &slice, const Options &options,
                Result &result) {
  macho::Image image;
  std::string error;

  if (!macho::parseImage(slice, image, error))
    return fail(result, UNSUITABLE, error);

  if (!image.hasSignature)
    return fail(result, NOT_SIGNED, "");

  signature::EmbeddedSignature embedded;

  if (!signature::readEmbeddedSignature(slice, image, embedded, error))
    return fail(result, INVALID, error);

  const macho::Segment *linkedit = image.findSegment("__LINKEDIT");

  if (uint64_t(image.signatureOffset) + image.signatureSize != slice.size() ||
      !linkedit ||
      linkedit->fileOffset + linkedit->fileSize != slice.size())
    return fail(result, INVALID, "the signature is not at the end of "
                                 "__LINKEDIT");

  const signature::CodeDirectory &primary = embedded.getPrimary();

  for (const signature::CodeDirectory &directory : embedded.directories) {
    if (directory.identifier != primary.identifier ||
        directory.teamID != primary.teamID)
      return fail(result, INVALID, "the CodeDirectories do not agree");

    if (!checkDirectory(slice, image, embedded, directory, options, result))
      return false;
  }

  if (!(primary.flags & signature::FlagAdhoc)) {
    if (!options.verifyCMS)
      return fail(result, INVALID, "the CMS signature cannot be checked");

    if (!options.verifyCMS(embedded, error))
      return fail(result, INVALID, error);
  }

  return true;
}

} // unnamed namespace

Result verifyMachO(const util::Bytes &data, const Options &options) {
  Result result;
  macho::Container container;
  std::string error;

  if (!macho::parseContainer(data, container, error)) {
    fail(result, UNSUITABLE, error);
    return result;
  }

  bool found = false;

  for (size_t i : macho::getSliceOrder(container, /*nativeFirst=*/true)) {
    const macho::Slice &entry = container.slices[i];
    const std::string arch =
        macho::getArchName(entry.cpuType, entry.cpuSubtype);

    if (!options.architecture.empty() && arch != options.architecture)
      continue;

    found = true;
    const util::Bytes slice(
        data.begin() + static_cast<ptrdiff_t>(entry.offset),
        data.begin() + static_cast<ptrdiff_t>(entry.offset + entry.size));

    if (!checkSlice(slice, options, result)) {
      // Apple's codesign names the architecture of an unsigned thin file,
      // too.
      if (container.fat || result.status == NOT_SIGNED)
        result.architecture = arch;

      return result;
    }
  }

  if (!found)
    fail(result, NO_ARCHITECTURE, "");

  return result;
}

} // namespace verify
