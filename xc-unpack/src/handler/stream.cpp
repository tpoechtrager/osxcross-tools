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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "handler/stream.h"

#include <algorithm>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"

namespace handler {

bool SourceInput::read(uint8_t *buffer, size_t capacity, size_t &count,
                       std::string &error) {
  count = static_cast<size_t>(
      std::min<uint64_t>(capacity, source.size() - position));

  if (!source.read(position, buffer, count, error))
    return false;

  position += count;
  return true;
}

bool copyRange(const archive::Source &source, uint64_t offset, uint64_t size,
               compress::Sink &sink, std::string &error) {
  std::vector<uint8_t> buffer(PieceSize);

  for (uint64_t done = 0; done < size;) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), size - done));

    if (!source.read(offset + done, buffer.data(), part, error))
      return false;

    if (!sink.write(buffer.data(), part)) {
      error = "cannot write the output";
      return false;
    }

    done += part;
  }

  return true;
}

namespace {

class HashSink : public compress::Sink {
public:
  explicit HashSink(crypto::Hasher &hasher) : hasher(hasher) {}

  bool write(const uint8_t *data, size_t size) override {
    hasher.update(data, size);
    return true;
  }

private:
  crypto::Hasher &hasher;
};

} // unnamed namespace

bool hashRange(const archive::Source &source, uint64_t offset, uint64_t size,
               bool sha256, std::string &digest, std::string &error) {
  std::unique_ptr<crypto::Hasher> hasher = crypto::getBackend().createHasher(
      sha256 ? crypto::SHA256 : crypto::SHA1);
  HashSink sink(*hasher);

  if (!copyRange(source, offset, size, sink, error))
    return false;

  uint8_t result[32];
  hasher->finish(result);
  digest = util::toHex(result, sha256 ? 32 : 20);
  return true;
}

} // namespace handler
