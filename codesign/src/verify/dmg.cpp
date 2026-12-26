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

#include "verify/dmg.h"

#include <map>
#include <memory>
#include <utility>

#include "dmg/dmg.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/stream-hash.h"

namespace verify {

namespace {

typedef std::pair<uint8_t, uint64_t> PageKind; // hash type and page size

// Reads the image once for all CodeDirectories: the first call computes the
// hashes of each of them that has the number of hashes that its pages need.
PageHashes makePageHashes(const dmg::Source &source, const dmg::Image &image,
                          const signature::EmbeddedSignature &embedded) {
  std::shared_ptr<std::map<PageKind, std::vector<util::Bytes>>> known(
      new std::map<PageKind, std::vector<util::Bytes>>);

  const uint64_t codeStart = image.dataStart;
  const uint64_t codeLimit = image.dataEnd - image.dataStart;

  return [&source, codeStart, codeLimit, &embedded,
          known](const signature::CodeDirectory &directory,
                 std::vector<util::Bytes> &hashes) {
    const PageKind kind(directory.hashType, directory.getPageSize());

    if (!known->count(kind)) {
      std::vector<signature::PageRequest> requests = {
          {kind.first, kind.second}};

      for (const signature::CodeDirectory &other : embedded.directories) {
        const uint64_t size = other.getPageSize();
        const uint64_t pages =
            size ? (codeLimit + size - 1) / size : (codeLimit ? 1 : 0);

        if (other.codeLimit == codeLimit && other.codeSlots.size() == pages &&
            PageKind(other.hashType, size) != kind)
          requests.push_back({other.hashType, size});
      }

      std::vector<std::vector<util::Bytes>> computed;
      const signature::ReadFunction read = [&source, codeStart](
                                               uint64_t offset,
                                               uint8_t *buffer, size_t size) {
        return source.read(codeStart + offset, buffer, size);
      };

      if (!signature::hashPagesFrom(read, codeLimit, requests, computed))
        return false;

      for (size_t i = 0; i < requests.size(); ++i)
        (*known)[PageKind(requests[i].hashType, requests[i].pageSize)] =
            std::move(computed[i]);
    }

    hashes = (*known)[kind];
    return true;
  };
}

} // unnamed namespace

Result verifyDiskImage(const util::Bytes &data, const Options &options) {
  return verifyDiskImage(dmg::MemorySource(data), options);
}

Result verifyDiskImage(const dmg::Source &source, const Options &options) {
  Result result;
  dmg::Image image;
  signature::EmbeddedSignature embedded;
  std::string error;

  if (!dmg::parseImage(source, image, error)) {
    result.status = UNSUITABLE;
    result.detail = error;
  } else if (!options.external && !image.signatureSize) {
    result.status = NOT_SIGNED;
  } else if (!(options.external
                   ? options.external->read(0, embedded, error)
                   : dmg::readDiskImageSignature(source, image, embedded,
                                                 error))) {
    result.status = INVALID;
    result.detail = error;
  } else {
    Components components;
    components.hasRepSpecific = true;
    components.repSpecific = image.repSpecific;
    checkSignature(makePageHashes(source, image, embedded),
                   image.dataEnd - image.dataStart, embedded, components,
                   options, result);
  }

  return result;
}

} // namespace verify
