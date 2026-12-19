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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/formats/archive/hashing-source.h"

#include <algorithm>
#include <vector>

#include "common/base/util/bytes.h"

namespace archive {

HashingSource::HashingSource(const Source &base,
                             crypto::HashAlgorithm algorithm)
    : base(base), hasher(crypto::getBackend().createHasher(algorithm)),
      next(0), inOrder(true) {}

bool HashingSource::read(uint64_t offset, uint8_t *buffer, size_t size,
                         std::string &error) const {
  if (!base.read(offset, buffer, size, error))
    return false;

  if (offset != next)
    inOrder = false;

  if (inOrder) {
    hasher->update(buffer, size);
    next = offset + size;
  }

  return true;
}

bool HashingSource::finish(std::string &digest, std::string &error) const {
  std::vector<uint8_t> buffer(1u << 20);

  while (inOrder && next < base.size()) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), base.size() - next));

    if (!read(next, buffer.data(), part, error))
      return false;
  }

  if (!inOrder) {
    error = "the data was not read in order";
    return false;
  }

  std::vector<uint8_t> sum(crypto::getDigestSize(hasher->getAlgorithm()));
  hasher->finish(sum.data());
  digest = util::toHex(sum);
  return true;
}

} // namespace archive
