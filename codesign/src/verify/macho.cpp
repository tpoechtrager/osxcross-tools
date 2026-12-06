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

namespace verify {

namespace {

bool fail(Result &result, Status status, const std::string &detail) {
  result.status = status;
  result.detail = detail;
  return false;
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

  Components components;
  components.hasInfoPlist = options.hasInfoPlist || image.infoPlistSize;
  components.infoPlist =
      options.hasInfoPlist
          ? options.infoPlist
          : util::Bytes(slice.begin() + static_cast<ptrdiff_t>(
                                            image.infoPlistOffset),
                        slice.begin() + static_cast<ptrdiff_t>(
                                            image.infoPlistOffset +
                                            image.infoPlistSize));
  components.hasResources = options.hasResources;
  components.resources = options.resources;
  return checkSignature(slice.data(), image.signatureOffset, embedded,
                        components, options, result);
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
      // Apple's codesign names the architecture of an unsigned thin file
      // and of a changed Info.plist, too.
      if (container.fat || result.status == NOT_SIGNED ||
          result.status == INVALID_INFO_PLIST)
        result.architecture = arch;

      return result;
    }
  }

  if (!found)
    fail(result, NO_ARCHITECTURE, "");

  return result;
}

} // namespace verify
