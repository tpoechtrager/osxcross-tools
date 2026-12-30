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

#ifndef OSXCROSS_COMMON_CODESIGN_DMG_IMAGE_H
#define OSXCROSS_COMMON_CODESIGN_DMG_IMAGE_H

// Disk images in Apple's UDIF format (.dmg) as code signing sees them.
//
// UDIF puts its header, the 512-byte "koly" trailer, at the end of the
// file. A signature goes between the data and the trailer, and two
// big-endian fields in the reserved space of the trailer record its
// offset and length (UDIFFileHeader in Apple's diskimagerep.cpp). The
// layout of the trailer is in common/base/udif/. The signature in it is the
// embedded signature of signature/. The notary service's ticket is an entry
// of that signature (slot 0x10002).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/codesign/signature/embedded.h"

namespace dmg {

// The largest signature that readDiskImageBlobs() reads into memory. The
// ticket of a large image is part of it (21 bytes for each signed file).
constexpr uint64_t MaxSignatureSize = 128u << 20;

// The bytes of an image, which can be too large for memory.
class Source {
public:
  virtual ~Source() {}
  virtual uint64_t getSize() const = 0;
  // Fills 'buffer' with the 'size' bytes at 'offset', or returns false.
  virtual bool read(uint64_t offset, uint8_t *buffer, size_t size) const = 0;
};

class MemorySource : public Source {
public:
  explicit MemorySource(const util::Bytes &data) : data(data) {}
  uint64_t getSize() const override { return data.size(); }
  bool read(uint64_t offset, uint8_t *buffer, size_t size) const override;

private:
  const util::Bytes &data;
};

class FileSource : public Source {
public:
  FileSource() : modificationTime(0) {}

  // False for anything but a regular file (or a link to one).
  bool open(const std::string &path);
  uint64_t getSize() const override { return reader.getSize(); }
  bool read(uint64_t offset, uint8_t *buffer, size_t size) const override;
  // Whether the file still has the size and the time of open().
  bool isUnchanged() const;

private:
  std::string path;
  platform::FileReader reader;
  int64_t modificationTime;
};

// An entry of the authentication table of an encrypted image.
struct AuthEntry {
  uint32_t mechanism;
  uint64_t offset;
  uint64_t length;
};

struct Image {
  Image()
      : encrypted(false), dataStart(0), dataEnd(0), signatureOffset(0),
        signatureSize(0), ticketOnly(false) {}

  bool encrypted;
  // The signature covers the bytes from dataStart to dataEnd. UDIF: from 0
  // to where the signature starts, which is the offset in the trailer, or
  // the trailer if that is 0. Encrypted: from the data fork to the end of
  // the file.
  uint64_t dataStart;
  uint64_t dataEnd;
  uint64_t signatureOffset;
  // 0 if the image is not signed and has no ticket.
  uint64_t signatureSize;
  // The signature holds nothing but a ticket of the notary service (stapled
  // to an image that is not signed), so the image is not signed.
  bool ticketOnly;
  // What Apple's codesign hashes into special slot 6 and identifies the
  // image by. UDIF: the trailer with dataEnd as the offset and 0 as the
  // length of the signature. Encrypted: the header.
  util::Bytes repSpecific;
  // The authentication table of an encrypted image.
  std::vector<AuthEntry> entries;
};

// True if the file ends with the trailer of UDIF, as parseUdifImage() takes
// it: the magic "koly", version 4 and at least 8 bytes before it.
bool hasUdifTrailer(const Source &source);

// Reads the trailer of a UDIF image. Fails for a file without one and for
// signature fields that do not describe a SuperBlob of an embedded signature
// right before the trailer (Apple's codesign: "disk image format
// unrecognized, invalid, or unsuitable").
bool parseUdifImage(const Source &source, Image &image, std::string &error);

// Reads the embedded signature of a signed disk image (the SuperBlob at
// image.signatureOffset). Fails for an image that is not signed ("code object
// is not signed at all") and for a signature that does not parse.
bool readDiskImageSignature(const util::Bytes &data, const Image &image,
                            signature::EmbeddedSignature &signature,
                            std::string &error);
bool readDiskImageSignature(const Source &source, const Image &image,
                            signature::EmbeddedSignature &signature,
                            std::string &error);

// Reads the entries of the signature of a UDIF image for a program that
// writes the SuperBlob again. Fails for what that would lose or what is
// ambiguous: two entries of one type, blobs that overlap or leave bytes
// unused, and more than MaxSignatureSize. An image without a signature has
// no entries.
bool readDiskImageBlobs(const Source &source, const Image &image,
                        std::vector<blob::Entry> &entries,
                        std::string &error);

// UDIF: the trailer of the image with a signature of 'signatureSize' bytes.
util::Bytes makeTrailer(const Image &image, size_t signatureSize);

} // namespace dmg

#endif // OSXCROSS_COMMON_CODESIGN_DMG_IMAGE_H
