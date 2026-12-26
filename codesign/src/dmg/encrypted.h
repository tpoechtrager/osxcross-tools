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

#ifndef OSXCROSS_CODESIGN_DMG_ENCRYPTED_H
#define OSXCROSS_CODESIGN_DMG_ENCRYPTED_H

// Encrypted disk images of hdiutil, of version 2: a header of 72 bytes that
// starts with "encrcdsa", an authentication table that points to the key
// blobs behind it, free space, and the encrypted data from
// dataForkStartOffset to the end of the file (__Encrypted_Header_V2 in
// Apple's encdiskimagerep.h). All numbers are big-endian.
//
//    0  magic "encrcdsa"
//    8  version 2
//   64  dataForkStartOffset (64 bit)
//   72  number of entries (32 bit)
//   76  entries of 20 bytes: mechanism (32 bit), offset from the start of the
//       file (64 bit) and length (64 bit)
//
// Code signing adds an entry of mechanism 3 with the SuperBlob of an
// embedded signature. The signature covers the data, and the header as
// special slot 6, but not the table. No password is needed for any of it.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "dmg/dmg.h"

namespace dmg {

constexpr size_t EncryptedHeaderSize = 72;
// The size that a write must not exceed to happen as a whole or not at all.
constexpr size_t SectorSize = 512;

extern const char *const SignatureTooLarge;

// True if the source starts with the header of an encrypted image of
// version 2. Apple's codesign also takes one half of the magic.
bool isEncryptedImage(const Source &source);

// Fails for a header area of more than 64 MiB or behind the end of the file,
// more than 1024 entries, a table or an entry outside of the header area, two
// signature entries, and a signature entry that does not hold a SuperBlob of
// its length. A signature without CodeDirectory counts as none, as for
// Apple's codesign.
bool parseEncryptedImage(const Source &source, Image &image,
                         std::string &error);

// The offset behind a table of 'count' entries.
uint64_t getAuthTableEnd(size_t count);

// The number of entries and the entries, as they are at offset 72.
util::Bytes encodeAuthTable(const std::vector<AuthEntry> &entries);

// Whether the header area has room for a signature of 'signatureSize' bytes.
// As for Apple's codesign, at least one byte must stay free.
bool fitsEncryptedImage(const Image &image, size_t signatureSize);

// The bytes of the image up to image.dataStart with 'signature', in the
// layout of Apple's codesign: the table with the signature entry in its old
// place or at the end, what the entries point to without gaps in their
// order, and zeros. 'entries' receives the new table if it is not null.
bool makeEncryptedHeader(const Source &source, const Image &image,
                         const util::Bytes &signature, util::Bytes &header,
                         std::string &error,
                         std::vector<AuthEntry> *entries = nullptr);

// A SuperBlob without blobs: what Apple's codesign leaves in an encrypted
// image when it removes the signature.
util::Bytes makeEmptySignature();

} // namespace dmg

#endif // OSXCROSS_CODESIGN_DMG_ENCRYPTED_H
