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

#include "common/tests/harness/known-archives.h"

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/tests/harness/fixtures.h"

namespace harness {

KnownArchiveFixture::KnownArchiveFixture(const std::string &path, bool right,
                                         bool dataFork) {
  std::vector<uint8_t> data = loadFile(path);

  if (dataFork) {
    const size_t length = (static_cast<size_t>(data.at(83)) << 24) |
                          (static_cast<size_t>(data.at(84)) << 16) |
                          (static_cast<size_t>(data.at(85)) << 8) | data.at(86);
    data = std::vector<uint8_t>(data.begin() + 128,
                                data.begin() + 128 + length);
  }

  sha256 = util::toHex(crypto::hash(crypto::SHA256, data));

  if (!right)
    sha256[0] = sha256[0] == '0' ? '1' : '0';

  const archive::KnownArchive entry = {data.size(), sha256.c_str(), nullptr,
                                       "Xcode",     "3.1",         "9M2199",
                                       "own,xcr",   "fixture.dmg"};
  table[0] = entry;
  archive::setKnownArchivesForTesting(table, 1);
}

KnownArchiveFixture::~KnownArchiveFixture() {
  archive::setKnownArchivesForTesting(nullptr, 0);
}

} // namespace harness
