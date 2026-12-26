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

#ifndef OSXCROSS_CODESIGN_TESTS_HARNESS_ENCRYPTED_IMAGE_H
#define OSXCROSS_CODESIGN_TESTS_HARNESS_ENCRYPTED_IMAGE_H

// Made-up encrypted disk images with the header of hdiutil (version 2),
// for the tests that need other sizes than the fixtures of
// scripts/fixtures/dmg.py.

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"

namespace harness {

// The mechanism and the length of each key blob.
typedef std::vector<std::pair<uint32_t, size_t>> KeyBlobs;

// The header of 72 bytes, the authentication table, the key blobs behind it,
// zeros up to 'headerSize' and 'dataSize' bytes of data.
util::Bytes makeEncryptedImage(size_t dataSize, size_t headerSize = 4096,
                               const KeyBlobs &blobs = {{1, 40}});

// The key blobs that the table of 'image' points to, one after the other.
util::Bytes getKeyBlobs(const util::Bytes &image);

// The data behind the header area.
util::Bytes getEncryptedData(const util::Bytes &image);

} // namespace harness

#endif // OSXCROSS_CODESIGN_TESTS_HARNESS_ENCRYPTED_IMAGE_H
