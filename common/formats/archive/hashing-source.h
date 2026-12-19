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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_HASHING_SOURCE_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_HASHING_SOURCE_H

// A Source that hashes the bytes that are read through it, for a reader that
// reads a stream once in order (a gzip stream: see gzip-cpio.h) and has to
// check the checksum of what it read without a second pass over it.

#include <memory>
#include <string>

#include "common/crypto/crypto.h"
#include "common/formats/archive/source.h"

namespace archive {

class HashingSource : public Source {
public:
  // 'base' must outlive the object.
  HashingSource(const Source &base, crypto::HashAlgorithm algorithm);

  uint64_t size() const override { return base.size(); }

  // Reads from 'base'. The bytes are hashed if they are the next ones after
  // the bytes that were read before; a read at another offset ends the
  // hashing (finish() then fails). One thread at a time.
  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

  // Reads what was not read yet, up to the end of 'base', and gives the
  // digest of all of it as lower case hexadecimal text. Fails if a read was
  // not in order or if reading fails. Call it once.
  bool finish(std::string &digest, std::string &error) const;

private:
  const Source &base;
  mutable std::unique_ptr<crypto::Hasher> hasher;
  mutable uint64_t next;
  mutable bool inOrder;
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_HASHING_SOURCE_H
