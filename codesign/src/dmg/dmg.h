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

#ifndef OSXCROSS_CODESIGN_DMG_DMG_H
#define OSXCROSS_CODESIGN_DMG_DMG_H

// Disk images as code signing sees them: Apple's UDIF format (.dmg) and the
// encrypted images of hdiutil (see encrypted.h).
//
// UDIF puts its header, the 512-byte "koly" trailer, at the end of the
// file. A signature goes between the data and the trailer, and two
// big-endian fields in the reserved space of the trailer record its
// offset and length (UDIFFileHeader in Apple's diskimagerep.cpp).
// codesign does not read the rest of the image, so the compression of the
// image does not matter. The layout of the trailer is in common/base/udif/. The
// signature in it is the embedded signature of signature/.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/codesign/signature/embedded.h"

namespace dmg {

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

// True for data that Apple's codesign takes as a disk image: the trailer of
// UDIF (DiskImageRep::candidate()), with the magic "koly" and version 4 at
// the end and at least 8 bytes before it (measured with Apple's codesign on
// macOS 26, which signs smaller files as plain files), or the header of an
// encrypted image.
bool isDiskImage(const util::Bytes &data);
bool isDiskImage(const Source &source);

// An entry of the authentication table of an encrypted image.
struct AuthEntry {
  uint32_t mechanism;
  uint64_t offset;
  uint64_t length;
};

struct Image {
  Image()
      : encrypted(false), dataStart(0), dataEnd(0), signatureOffset(0),
        signatureSize(0) {}

  bool encrypted;
  // The signature covers the bytes from dataStart to dataEnd. UDIF: from 0
  // to where the signature starts, which is the offset in the trailer, or
  // the trailer if that is 0. Encrypted: from the data fork to the end of
  // the file.
  uint64_t dataStart;
  uint64_t dataEnd;
  uint64_t signatureOffset;
  // 0 if the image is not signed.
  uint64_t signatureSize;
  // What Apple's codesign hashes into special slot 6 and identifies the
  // image by. UDIF: the trailer with dataEnd as the offset and 0 as the
  // length of the signature. Encrypted: the header.
  util::Bytes repSpecific;
  // The authentication table of an encrypted image.
  std::vector<AuthEntry> entries;
};

// "disk image" or "encrypted disk image", as Apple's codesign shows it.
const char *getFormatName(const Image &image);

// Reads the trailer or the header of a disk image. Fails for a UDIF image
// whose signature fields do not describe a SuperBlob of an embedded
// signature right before the trailer, and for the errors of
// parseEncryptedImage() (Apple's codesign: "disk image format unrecognized,
// invalid, or unsuitable").
bool parseImage(const util::Bytes &data, Image &image, std::string &error);
bool parseImage(const Source &source, Image &image, std::string &error);

// Reads the embedded signature of a signed disk image (the SuperBlob at
// image.signatureOffset). Fails for an image that is not signed ("code object
// is not signed at all") and for a signature that does not parse.
bool readDiskImageSignature(const util::Bytes &data, const Image &image,
                            signature::EmbeddedSignature &signature,
                            std::string &error);
bool readDiskImageSignature(const Source &source, const Image &image,
                            signature::EmbeddedSignature &signature,
                            std::string &error);

// UDIF: the trailer of the image with a signature of 'signatureSize' bytes.
util::Bytes makeTrailer(const Image &image, size_t signatureSize);

// UDIF: the data of the image up to image.dataEnd, 'signature' and the
// trailer with the offset and the length of the signature.
util::Bytes assemble(const util::Bytes &data, const Image &image,
                     const util::Bytes &signature);

} // namespace dmg

#endif // OSXCROSS_CODESIGN_DMG_DMG_H
