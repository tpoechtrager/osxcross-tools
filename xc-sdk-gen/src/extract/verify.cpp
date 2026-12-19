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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/verify.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"

namespace extract {

bool Sha1Verifier::start(const archive::Source &source,
                         const std::string &digest, std::string &error) {
  expected = digest;
  ok = false;
  finished = false;
  done = 0;
  total = source.size();
  message.clear();

  if (!thread.start([this, &source]() { work(source); })) {
    error = "cannot start a thread";
    return false;
  }

  started = true;
  return true;
}

void Sha1Verifier::cancel() {
  cancelled = true;
  thread.join();
  started = false;
}

bool Sha1Verifier::finish(std::string &error) {
  thread.join();
  started = false;

  if (!ok)
    error = message;

  return ok;
}

void Sha1Verifier::work(const archive::Source &source) {
  compute(source);
  finished = true;
}

void Sha1Verifier::compute(const archive::Source &source) {
  std::unique_ptr<crypto::Hasher> hash =
      crypto::getBackend().createHasher(crypto::SHA1);
  std::vector<uint8_t> buffer(4u << 20);
  uint64_t total = source.size();

  for (uint64_t pos = 0; pos < total; ) {
    if (cancelled) {
      message = "cancelled";
      return;
    }

    size_t step = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), total - pos));

    if (!source.read(pos, buffer.data(), step, message))
      return;

    hash->update(buffer.data(), step);
    pos += step;
    done = pos;
  }

  uint8_t digest[20];
  hash->finish(digest);
  const std::string have = util::toHex(digest, sizeof(digest));
  std::string want = expected;

  for (char &c : want) {
    if (c >= 'A' && c <= 'F')
      c = static_cast<char>(c - 'A' + 'a');
  }

  if (have != want) {
    message = "the SHA-1 of the Content is " + have + ", the archive says " +
              want + ": the file is damaged";
    return;
  }

  ok = true;
}

} // namespace extract
