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

#include <algorithm>
#include <vector>

#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"

namespace verify {

namespace {

bool fail(Result &result, Status status, const std::string &detail) {
  result.status = status;
  result.detail = detail;
  return false;
}

// MachORep::candidate() of Apple's libsecurity_codesigning: other files,
// such as object files, are plain files for Apple's codesign, and it names
// no architecture when they are not signed.
bool isCode(const util::Bytes &slice) {
  macho::Image image;
  std::string ignored;

  if (!macho::parseImage(slice, image, ignored))
    return false;

  switch (image.fileType) {
  case macho::FileTypeExecute:
  case macho::FileTypeDylib:
  case macho::FileTypeDylinker:
  case macho::FileTypeBundle:
  case macho::FileTypeKextBundle:
  case macho::FileTypePreload:
    return true;
  default:
    return false;
  }
}

// Whether the signature is behind the load commands and all segments. It
// covers only what is in front of it.
bool isBehindContent(const macho::Image &image) {
  const uint64_t offset = image.signatureOffset;

  if (offset < uint64_t(image.headerSize) + image.commandsSize)
    return false;

  const macho::Segment *linkedit = image.findSegment("__LINKEDIT");

  for (const macho::Segment &segment : image.segments) {
    const uint64_t size = &segment == linkedit ? 0 : segment.fileSize;

    if (segment.fileSize && segment.fileOffset + size > offset)
      return false;
  }

  return true;
}

bool checkSlice(const util::Bytes &slice, const Options &options,
                Result &result) {
  macho::Image image;
  std::string error;

  if (!macho::parseImage(slice, image, error))
    return fail(result, UNSUITABLE, error);

  if (!options.external && !image.hasSignature)
    return fail(result, NOT_SIGNED, "");

  if (image.hasSignature && !isBehindContent(image))
    return fail(result, INVALID, "the signature does not cover the code");

  signature::EmbeddedSignature embedded;

  if (options.external) {
    if (image.hasSignature &&
        uint64_t(image.signatureOffset) + image.signatureSize != slice.size())
      return fail(result, INVALID, "data after the embedded signature");

    if (!options.external->read(image.cpuType, embedded, error))
      return fail(result, INVALID, error);
  } else {
    if (!signature::readEmbeddedSignature(slice, image, embedded, error))
      return fail(result, INVALID, error);

    const macho::Segment *linkedit = image.findSegment("__LINKEDIT");
    const uint64_t end = uint64_t(image.signatureOffset) + image.signatureSize;

    if (end != slice.size() || !linkedit ||
        linkedit->fileOffset + linkedit->fileSize != slice.size())
      return fail(result, INVALID, "the signature is not at the end of "
                                   "__LINKEDIT");
  }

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
  const uint64_t limit = image.hasSignature ? image.signatureOffset
                                            : slice.size();
  return checkSignature(slice.data(), limit, embedded,
                        components, options, result);
}

// Whether each byte of a universal file belongs to its header or to one of
// the slices, which have a signature each, or is padding: zeros, and
// between two slices less of them than the alignment. Apple's codesign on
// macOS 26 allows any number of zeros after the header, but no byte after
// the last slice (Universal::Universal() of Apple's
// libsecurity_utilities).
bool hasOnlyPadding(const util::Bytes &data,
                    const macho::Container &container) {
  std::vector<macho::Slice> slices = container.slices;
  std::sort(slices.begin(), slices.end(),
            [](const macho::Slice &a, const macho::Slice &b) {
              return a.offset < b.offset;
            });
  uint64_t end = container.headerSize;

  for (size_t i = 0; i < slices.size(); ++i) {
    const macho::Slice &slice = slices[i];

    if (i && slice.offset - end >= uint64_t(1) << slice.align)
      return false;

    if (std::any_of(data.begin() + static_cast<ptrdiff_t>(end),
                    data.begin() + static_cast<ptrdiff_t>(slice.offset),
                    [](uint8_t byte) { return byte != 0; }))
      return false;

    end = slice.offset + slice.size;
  }

  return end == data.size();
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
      // Apple's codesign names the architecture of thin files, too, but
      // not for CodeResources.
      if ((result.status == NOT_SIGNED && isCode(slice)) ||
          result.status == INVALID || result.status == UNTRUSTED ||
          result.status == EXPIRED || result.status == INVALID_INFO_PLIST ||
          result.status == UNSUPPORTED_SIGNATURE)
        result.architecture = arch;

      return result;
    }
  }

  if (!found)
    fail(result, NO_ARCHITECTURE, "");

  // As SecStaticCode::handleOtherArchitectures() of Apple's
  // libsecurity_codesigning.
  for (const VerifiedCode &code : result.verified) {
    if (code.getSignature().getPrimary().teamID !=
        result.verified.front().getSignature().getPrimary().teamID) {
      fail(result, UNSUPPORTED_SIGNATURE,
           "the architectures have different team IDs");
      break;
    }
  }

  if (result.status == VALID && options.strict && container.fat &&
      !hasOnlyPadding(data, container))
    fail(result, BAD_MAIN_EXECUTABLE, "data between or after the slices");

  return result;
}

} // namespace verify
