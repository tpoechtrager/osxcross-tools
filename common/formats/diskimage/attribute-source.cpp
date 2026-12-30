/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                        *
 ***********************************************************************/

#include "common/formats/diskimage/attribute-source.h"

#include <cerrno>
#include <cstring>

#include "common/base/platform/attributes.h"
#include "common/crypto/crypto.h"

namespace diskimage {

namespace {

std::vector<uint8_t> getDigest(const std::vector<uint8_t> &value) {
  const std::unique_ptr<crypto::Hasher> hasher =
      crypto::getBackend().createHasher(crypto::SHA256);
  std::vector<uint8_t> digest(crypto::getDigestSize(crypto::SHA256));
  hasher->update(value.data(), value.size());
  hasher->finish(digest.data());
  return digest;
}

} // unnamed namespace

AttributeSource::AttributeSource(const std::shared_ptr<AttributeCache> &cache,
                                 const std::string &path,
                                 const std::string &name,
                                 const std::vector<uint8_t> &value)
    : cache(cache), path(path), name(name), length(value.size()),
      digest(getDigest(value)) {}

bool AttributeSource::read(uint64_t offset, uint8_t *buffer, size_t count,
                           std::string &error) const {
  const platform::MutexLock lock(cache->mutex);

  if (cache->owner != this) {
    cache->owner = nullptr;

    const bool read =
        platform::readEntryAttribute(path, name, cache->value, length);

    if (!read && errno != EFBIG) {
      error = path + ": " + name + ": " + platform::getErrorMessage(errno);
      return false;
    }

    // EFBIG: it has grown.
    if (!read || cache->value.size() != length ||
        getDigest(cache->value) != digest) {
      error = path + ": " + name + " changed while the image was made";
      return false;
    }

    cache->owner = this;
  }

  if (offset > length || count > length - offset) {
    error = path + ": " + name + ": read outside of the attribute";
    return false;
  }

  memcpy(buffer, cache->value.data() + offset, count);
  return true;
}

} // namespace diskimage
