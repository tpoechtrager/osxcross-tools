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

#include "dmg/encrypted.h"

#include <algorithm>
#include <cstring>

#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"

namespace dmg {

const char *const SignatureTooLarge =
    "the signature does not fit in front of the data of the encrypted image";

namespace {

constexpr uint32_t SignatureMechanism = 3;
constexpr uint32_t Version = 2;
constexpr size_t VersionField = 8;
constexpr size_t DataStartField = 64;
constexpr size_t EntrySize = 20;
constexpr uint32_t MaximumEntries = 1024;
// hdiutil leaves 122368 bytes. The area is read into memory.
constexpr uint64_t MaximumHeaderArea = 64 << 20;
constexpr size_t SuperBlobHeaderSize = 12;
constexpr size_t IndexEntrySize = 8;

// Whether 'blob' has a CodeDirectory, or an index that cannot be read (which
// the reader of the signature reports).
bool hasCodeDirectory(const util::Bytes &blob) {
  const uint32_t count = util::readBE32(blob.data() + 8);

  if (count > (blob.size() - SuperBlobHeaderSize) / IndexEntrySize)
    return true;

  for (uint32_t i = 0; i < count; ++i) {
    if (util::readBE32(blob.data() + SuperBlobHeaderSize +
                       i * IndexEntrySize) == signature::SlotCodeDirectory)
      return true;
  }

  return false;
}

// The entry of the signature, or the number of entries if there is none.
size_t findSignature(const std::vector<AuthEntry> &entries) {
  size_t index = 0;

  while (index < entries.size() &&
         entries[index].mechanism != SignatureMechanism)
    ++index;

  return index;
}

// The table with the entry of a signature of 'signatureSize' bytes and the
// offsets of the new layout; 'end' receives the end of the last one.
std::vector<AuthEntry> layOut(const Image &image, size_t signatureSize,
                              uint64_t &end) {
  std::vector<AuthEntry> entries = image.entries;
  const size_t index = findSignature(entries);

  if (index == entries.size())
    entries.push_back({SignatureMechanism, 0, 0});

  entries[index].length = signatureSize;
  end = getAuthTableEnd(entries.size());

  for (AuthEntry &entry : entries) {
    entry.offset = end;
    end += entry.length;
  }

  return entries;
}

} // unnamed namespace

bool isEncryptedImage(const Source &source) {
  uint8_t start[VersionField + 4];

  return source.getSize() >= EncryptedHeaderSize &&
         source.read(0, start, sizeof(start)) &&
         !memcmp(start, "encrcdsa", 8) &&
         util::readBE32(start + VersionField) == Version;
}

bool parseEncryptedImage(const Source &source, Image &image,
                         std::string &error) {
  Image result;
  util::Bytes header(EncryptedHeaderSize + 4);

  result.encrypted = true;
  result.dataEnd = source.getSize();

  if (!isEncryptedImage(source) ||
      !source.read(0, header.data(), header.size())) {
    error = "not an encrypted disk image";
    return false;
  }

  result.dataStart = util::readBE64(header.data() + DataStartField);
  const uint32_t count = util::readBE32(header.data() + EncryptedHeaderSize);

  if (result.dataStart > result.dataEnd ||
      result.dataStart > MaximumHeaderArea) {
    error = "invalid start of the encrypted data";
    return false;
  }

  if (count > MaximumEntries || getAuthTableEnd(count) > result.dataStart) {
    error = "the authentication table does not fit in front of the data";
    return false;
  }

  util::Bytes table(count * EntrySize);

  if (!source.read(header.size(), table.data(), table.size())) {
    error = "cannot read the authentication table";
    return false;
  }

  bool hasSignature = false;

  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t *data = table.data() + i * EntrySize;
    const AuthEntry entry = {util::readBE32(data), util::readBE64(data + 4),
                             util::readBE64(data + 12)};

    if (entry.length && (entry.offset < getAuthTableEnd(count) ||
                         entry.length > result.dataStart ||
                         entry.offset > result.dataStart - entry.length)) {
      error = "an authentication entry is outside of the header";
      return false;
    }

    result.entries.push_back(entry);

    if (entry.mechanism != SignatureMechanism)
      continue;

    if (hasSignature || !entry.offset != !entry.length) {
      error = "invalid signature entry";
      return false;
    }

    hasSignature = true;

    if (!entry.length)
      continue;

    util::Bytes blob(static_cast<size_t>(entry.length));

    if (entry.length < SuperBlobHeaderSize ||
        !source.read(entry.offset, blob.data(), blob.size()) ||
        util::readBE32(blob.data()) != blob::MagicEmbeddedSignature ||
        util::readBE32(blob.data() + 4) != entry.length) {
      error = "the signature is not a SuperBlob of its length";
      return false;
    }

    if (hasCodeDirectory(blob)) {
      result.signatureOffset = entry.offset;
      result.signatureSize = entry.length;
    }
  }

  result.repSpecific.assign(header.begin(),
                            header.begin() + EncryptedHeaderSize);
  image = result;
  return true;
}

uint64_t getAuthTableEnd(size_t count) {
  return EncryptedHeaderSize + 4 + static_cast<uint64_t>(count) * EntrySize;
}

util::Bytes encodeAuthTable(const std::vector<AuthEntry> &entries) {
  util::Bytes table(4 + entries.size() * EntrySize);
  util::writeBE32(table.data(), static_cast<uint32_t>(entries.size()));

  for (size_t i = 0; i < entries.size(); ++i) {
    uint8_t *data = table.data() + 4 + i * EntrySize;
    util::writeBE32(data, entries[i].mechanism);
    util::writeBE64(data + 4, entries[i].offset);
    util::writeBE64(data + 12, entries[i].length);
  }

  return table;
}

bool fitsEncryptedImage(const Image &image, size_t signatureSize) {
  uint64_t end;
  layOut(image, signatureSize, end);
  return end < image.dataStart;
}

bool makeEncryptedHeader(const Source &source, const Image &image,
                         const util::Bytes &signature, util::Bytes &header,
                         std::string &error, std::vector<AuthEntry> *entries) {
  uint64_t end;
  const std::vector<AuthEntry> laidOut = layOut(image, signature.size(), end);

  // Each length is at most dataStart, so the sum of 1025 cannot overflow.
  if (end >= image.dataStart) {
    error = SignatureTooLarge;
    return false;
  }

  util::Bytes result(static_cast<size_t>(image.dataStart), 0);
  const util::Bytes table = encodeAuthTable(laidOut);
  std::copy(image.repSpecific.begin(), image.repSpecific.end(),
            result.begin());
  std::copy(table.begin(), table.end(),
            result.begin() + EncryptedHeaderSize);
  const size_t index = findSignature(laidOut);

  for (size_t i = 0; i < laidOut.size(); ++i) {
    uint8_t *to = result.data() + laidOut[i].offset;
    const size_t length = static_cast<size_t>(laidOut[i].length);

    if (i == index) {
      std::copy(signature.begin(), signature.end(), to);
    } else if (length &&
               !source.read(image.entries[i].offset, to, length)) {
      error = "cannot read the file";
      return false;
    }
  }

  if (entries)
    *entries = laidOut;

  header.swap(result);
  return true;
}

util::Bytes makeEmptySignature() {
  util::Bytes blob(SuperBlobHeaderSize, 0);
  util::writeBE32(blob.data(), blob::MagicEmbeddedSignature);
  util::writeBE32(blob.data() + 4, SuperBlobHeaderSize);
  return blob;
}

} // namespace dmg
