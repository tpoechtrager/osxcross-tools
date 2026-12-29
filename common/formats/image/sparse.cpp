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

#include "common/formats/image/sparse.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/base/util/text.h"

namespace image {

namespace {

const uint64_t SectorBytes = 512;

// Of a .sparseimage: the header and each further part of the index.
const size_t NodeSize = 4096;
const size_t HeaderTable = 64; // where the band numbers start
const size_t NodeTable = 56;
const uint32_t Version = 3;

// Limits that keep the memory for the index small.
const uint64_t MaxBandSize = 1u << 30;
const uint64_t MaxBandCount = 1u << 24;
const uint64_t MaxDiskSize = uint64_t(1) << 50;
const uint64_t MaxInfoSize = 1u << 20;
// The names in bands/.
const uint64_t MaxNameBytes = 256u << 20;

const size_t MaxReaders = 16;

// Whether 'name' is a hexadecimal number as a band file is named; 'canonical'
// if it has no leading zeros and no capitals.
bool parseBandName(const std::string &name, uint64_t &band, bool &canonical) {
  if (name.empty() || name.size() > 16)
    return false;

  band = 0;
  canonical = name.size() == 1 || name[0] != '0';

  for (char c : name) {
    unsigned digit;

    if (c >= '0' && c <= '9') {
      digit = static_cast<unsigned>(c - '0');
    } else if (c >= 'a' && c <= 'f') {
      digit = static_cast<unsigned>(c - 'a' + 10);
    } else if (c >= 'A' && c <= 'F') {
      digit = static_cast<unsigned>(c - 'A' + 10);
      canonical = false;
    } else {
      return false;
    }

    band = band * 16 + digit;
  }

  return true;
}

std::string bandName(uint64_t band) {
  std::string name;

  do {
    name.insert(name.begin(), "0123456789abcdef"[band % 16]);
    band /= 16;
  } while (band != 0);

  return name;
}

// A number of Info.plist, which may be an integer or a string of digits.
bool readNumber(const plist::Value &value, uint64_t &number) {
  if (value.type != plist::Value::INTEGER && !value.isString())
    return false;

  const std::string &text = value.string;

  if (text.empty() || text.size() > 19 ||
      text.find_first_not_of("0123456789") != std::string::npos)
    return false;

  number = 0;

  for (char c : text)
    number = number * 10 + static_cast<uint64_t>(c - '0');

  return true;
}

} // unnamed namespace

SparseImage::SparseImage()
    : file(nullptr), diskSize(0), bandSize(0), bandCount(0) {}

SparseImage::~SparseImage() {}

bool SparseImage::detect(const archive::Source &file) {
  uint8_t magic[4];
  std::string error;
  return file.size() >= NodeSize &&
         file.read(0, magic, sizeof(magic), error) &&
         std::memcmp(magic, "sprs", sizeof(magic)) == 0;
}

bool SparseImage::isEncrypted(const archive::Source &file) {
  uint8_t magic[8];
  std::string error;
  return file.size() >= sizeof(magic) &&
         file.read(0, magic, sizeof(magic), error) &&
         std::memcmp(magic, "encrcdsa", sizeof(magic)) == 0;
}

bool SparseImage::setGeometry(uint64_t size, uint64_t bytesPerBand,
                              std::string &error) {
  if (bytesPerBand == 0 || bytesPerBand > MaxBandSize) {
    error = "the size of the bands is not supported: " +
            std::to_string(bytesPerBand) + " bytes";
    return false;
  }

  if (size == 0 || size > MaxDiskSize ||
      (size - 1) / bytesPerBand >= MaxBandCount) {
    error = "the size of the disk is not supported: " + std::to_string(size) +
            " bytes";
    return false;
  }

  diskSize = size;
  bandSize = bytesPerBand;
  bandCount = (size - 1) / bytesPerBand + 1;
  return true;
}

bool SparseImage::open(const archive::Source &source, std::string &error) {
  file = &source;
  stored.clear();

  if (isEncrypted(source)) {
    error = "encrypted disk images are not supported";
    return false;
  }

  if (!detect(source)) {
    error = "not a sparse image";
    return false;
  }

  return readIndex(error);
}

// Adds the bands that the table of the index part at 'node' names. 'end' is
// set to the offset behind the last band.
bool SparseImage::addBands(uint64_t node, const uint8_t *table, size_t slots,
                           uint64_t &end, std::string &error) {
  end = node + NodeSize;

  for (size_t slot = 0; slot < slots; ++slot) {
    const uint32_t number = util::readBE32(table + 4 * slot);

    if (number == 0)
      continue;

    if (number > bandCount) {
      error = "the index names band " + std::to_string(number) +
              " of a disk with " + std::to_string(bandCount) + " bands";
      return false;
    }

    // At most MaxBandCount bands of MaxBandSize bytes: no overflow.
    const uint64_t offset = node + NodeSize + slot * bandSize;

    if (offset >= file->size()) {
      error = "band " + std::to_string(number) +
              " is behind the end of the file";
      return false;
    }

    if (!stored.insert(std::make_pair(number - 1, offset)).second) {
      error = "the index names band " + std::to_string(number) + " twice";
      return false;
    }

    end = offset + bandSize;
  }

  return true;
}

bool SparseImage::readIndex(std::string &error) {
  uint8_t node[NodeSize];

  if (!file->read(0, node, sizeof(node), error))
    return false;

  if (util::readBE32(node + 4) != Version) {
    error = "unsupported version of the sparse image: " +
            std::to_string(util::readBE32(node + 4));
    return false;
  }

  if (!setGeometry(util::readBE32(node + 16) * SectorBytes,
                   util::readBE32(node + 8) * SectorBytes, error))
    return false;

  uint64_t offset = 0;
  uint64_t next = util::readBE64(node + 20);
  uint64_t end = 0;

  if (!addBands(offset, node + HeaderTable, (NodeSize - HeaderTable) / 4, end,
                error))
    return false;

  // Each part is behind the bands of the one before it, so that the chain
  // cannot loop.
  while (next != 0) {
    if (next < end || next > file->size() ||
        file->size() - next < NodeSize) {
      error = "the index continues at a wrong offset: " + std::to_string(next);
      return false;
    }

    offset = next;

    if (!file->read(offset, node, sizeof(node), error))
      return false;

    if (std::memcmp(node, "sprs", 4) != 0) {
      error = "no index at offset " + std::to_string(offset);
      return false;
    }

    next = util::readBE64(node + 12);

    if (!addBands(offset, node + NodeTable, (NodeSize - NodeTable) / 4, end,
                  error))
      return false;
  }

  return true;
}

bool SparseImage::readInfo(platform::Directory &directory,
                           std::string &error) {
  platform::FileReader reader;
  error = "cannot read Info.plist";

  if (!directory.openFile("Info.plist", reader) ||
      reader.getSize() > MaxInfoSize)
    return false;

  std::string text(static_cast<size_t>(reader.getSize()), '\0');
  size_t count = 0;

  if (!text.empty() &&
      (!reader.read(0, &text[0], text.size(), count) || count != text.size()))
    return false;

  plist::Value root;
  uint64_t size = 0, bytesPerBand = 0;
  error = "Info.plist does not describe a sparse bundle";

  if (!plist::parse(text, root) ||
      root["diskimage-bundle-type"].string !=
          "com.apple.diskimage.sparsebundle" ||
      !readNumber(root["size"], size) ||
      !readNumber(root["band-size"], bytesPerBand))
    return false;

  return setGeometry(size, bytesPerBand, error);
}

bool SparseImage::readBandNames(std::string &error) {
  std::vector<std::string> names;

  if (!bands.listNames(names, MaxNameBytes)) {
    error = "cannot read bands/";
    return false;
  }

  for (const std::string &name : names) {
    const std::string shown = "bands/" + util::escape(name);
    platform::FileInfo info;

    if (!bands.getInfo(name, info)) {
      error = "cannot read " + shown;
      return false;
    }

    if (info.type != platform::FILE_REGULAR) {
      error = shown + " is not a regular file";
      return false;
    }

    uint64_t band = 0;
    bool canonical = false;

    // Other files, such as .DS_Store, are no bands.
    if (!parseBandName(name, band, canonical))
      continue;

    if (!canonical) {
      error = shown + " is not named as a band";
      return false;
    }

    if (band >= bandCount) {
      error = shown + " is behind the end of the disk";
      return false;
    }

    if (info.size > bandSize) {
      error = shown + " is larger than a band";
      return false;
    }

    stored[band] = 0;
  }

  return true;
}

bool SparseImage::openBundle(const std::string &path, std::string &error) {
  file = nullptr;
  stored.clear();
  readers.clear();

  platform::Directory directory;

  if (!directory.openRoot(path)) {
    error = "cannot open the directory";
    return false;
  }

  platform::FileReader token;

  if (directory.openFile("token", token)) {
    uint8_t magic[8] = {};
    size_t count = 0;

    if (token.read(0, magic, sizeof(magic), count) && count == sizeof(magic) &&
        std::memcmp(magic, "encrcdsa", sizeof(magic)) == 0) {
      error = "encrypted disk images are not supported";
      return false;
    }
  }

  if (!readInfo(directory, error))
    return false;

  if (!directory.openChild("bands", bands)) {
    error = "cannot open bands/";
    return false;
  }

  return readBandNames(error);
}

SparseImage::Reader SparseImage::openBand(uint64_t band,
                                          std::string &error) const {
  platform::MutexLock lock(mutex);

  for (auto it = readers.begin(); it != readers.end(); ++it) {
    if (it->first == band) {
      readers.splice(readers.begin(), readers, it);
      return readers.front().second;
    }
  }

  Reader reader = std::make_shared<platform::FileReader>();

  if (!bands.openFile(bandName(band), *reader)) {
    error = "cannot open bands/" + bandName(band);
    return Reader();
  }

  readers.push_front(std::make_pair(band, reader));

  if (readers.size() > MaxReaders)
    readers.pop_back();

  return reader;
}

bool SparseImage::read(uint64_t offset, uint8_t *buffer, size_t size,
                       std::string &error) const {
  if (offset > diskSize || size > diskSize - offset) {
    error = "read behind the end of the disk";
    return false;
  }

  while (size != 0) {
    const uint64_t band = offset / bandSize;
    const uint64_t within = offset % bandSize;
    const size_t length =
        static_cast<size_t>(std::min<uint64_t>(size, bandSize - within));
    const std::map<uint64_t, uint64_t>::const_iterator found =
        stored.find(band);
    size_t count = 0; // the bytes that the image stores

    if (found != stored.end() && file) {
      const uint64_t start = found->second + within;

      if (start < file->size()) {
        count = static_cast<size_t>(
            std::min<uint64_t>(length, file->size() - start));

        if (!file->read(start, buffer, count, error))
          return false;
      }
    } else if (found != stored.end()) {
      const Reader reader = openBand(band, error);

      if (!reader)
        return false;

      if (!reader->read(within, buffer, length, count)) {
        error = "cannot read bands/" + bandName(band);
        return false;
      }
    }

    std::memset(buffer + count, 0, length - count);
    buffer += length;
    offset += length;
    size -= length;
  }

  return true;
}

} // namespace image
