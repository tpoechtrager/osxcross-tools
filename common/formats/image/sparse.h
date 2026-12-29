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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_SPARSE_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_SPARSE_H

#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/formats/archive/source.h"

namespace image {

// A sparse disk image of hdiutil: a .sparseimage file (UDSP) or a
// .sparsebundle directory (UDSB). The disk is divided into bands of one size,
// and only bands that were written are stored. All other bytes are zeros, as
// are the bytes behind the end of a band that is stored in part.
//
// The layout follows the format description of libmodi ("Mac OS disk image
// types"). It does not describe how the index of a .sparseimage with more than
// 1008 bands continues. The offsets used here for that were not confirmed
// with an image of Apple's hdiutil.
class SparseImage : public archive::Source {
public:
  SparseImage();
  ~SparseImage();

  SparseImage(const SparseImage &) = delete;
  SparseImage &operator=(const SparseImage &) = delete;

  // Whether 'file' starts like a .sparseimage.
  static bool detect(const archive::Source &file);
  // Whether 'file' starts like an encrypted disk image.
  static bool isEncrypted(const archive::Source &file);

  // Reads the index of a .sparseimage. 'file' must stay valid as long as the
  // image is used.
  bool open(const archive::Source &file, std::string &error);

  // Reads Info.plist and the names in bands/ of the .sparsebundle directory
  // 'path'. Entries of bands/ that are not regular files are an error, and no
  // symbolic link below 'path' is followed.
  bool openBundle(const std::string &path, std::string &error);

  bool isBundle() const { return file == nullptr; }
  uint64_t getBandSize() const { return bandSize; }
  // The number of bands of the whole disk, and of those that are stored.
  uint64_t getBandCount() const { return bandCount; }
  uint64_t getStoredBandCount() const { return stored.size(); }

  uint64_t size() const override { return diskSize; }

  // May be called by several threads at once.
  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override;

private:
  typedef std::shared_ptr<platform::FileReader> Reader;

  bool readIndex(std::string &error);
  bool setGeometry(uint64_t size, uint64_t bytesPerBand, std::string &error);
  bool addBands(uint64_t node, const uint8_t *table, size_t slots,
                uint64_t &end, std::string &error);
  bool readInfo(platform::Directory &directory, std::string &error);
  bool readBandNames(std::string &error);
  Reader openBand(uint64_t band, std::string &error) const;

  const archive::Source *file; // null: a bundle
  uint64_t diskSize;
  uint64_t bandSize;
  uint64_t bandCount;
  // The stored bands. The value is the offset of the band in a .sparseimage
  // and unused for a bundle.
  std::map<uint64_t, uint64_t> stored;

  mutable platform::Directory bands;
  // The band files of a bundle that were read last, the newest at the front.
  mutable platform::Mutex mutex;
  mutable std::list<std::pair<uint64_t, Reader> > readers;
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_SPARSE_H
