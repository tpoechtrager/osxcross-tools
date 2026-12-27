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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_CAR_READER_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_CAR_READER_H

// Reads compiled asset catalogs (Assets.car, see car.h) and checks them: the
// fields with a known value, the lengths, and that the key format, the
// appearances, the facets, the masks and the icon sizes match the renditions.
// Not checked: blocks that nothing refers to, and that the padding between the
// blocks is zero. tests/scripts/car-check.py checks both.
//
// The rules come from files of actool of Xcode 27.3 for macOS, iOS, Mac
// Catalyst, tvOS, watchOS and visionOS. Files of other versions can differ and
// are then refused.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/bom-store.h"
#include "common/formats/archive/source.h"
#include "common/formats/image/car.h"

namespace image {

struct CarTlv {
  uint32_t tag;
  util::Bytes value;
};

struct CarRendition {
  CarKey key; // with the identifier, without attributes that are 0
  uint32_t flags;
  uint32_t width; // in pixels
  uint32_t height;
  uint32_t scale;     // times 100
  std::string format; // such as "ARGB"; empty for colors and icon sizes
  uint32_t space;
  uint16_t layout;
  std::string name;
  std::vector<CarTlv> tlvs;

  CarColor color;                 // of layout 1009
  std::vector<CarIconSize> sizes; // of layout 1010
  std::string type;               // of the data, layout 1000

  uint32_t block;
  uint32_t offset; // of the content in the block
};

struct CarFacet {
  std::string name; // in NFD
  uint16_t identifier;
  uint16_t part;
  std::vector<uint32_t> masks; // in the order of the key format
};

struct CarMetadata {
  std::string platform; // such as "macosx"
  std::string deploymentTarget;
  std::string producer;
  std::string thinning;
};

class CarReader {
public:
  // The source must outlive the reader.
  explicit CarReader(const archive::Source &source);

  // Reads everything but the pixels. Call it once, before the functions below.
  bool open(std::string &error);

  const CarMetadata &getMetadata() const { return metadata; }
  const std::vector<uint16_t> &getFormat() const { return format; }
  const std::vector<std::pair<std::string, uint16_t>> &getAppearances() const {
    return appearances;
  }
  const std::vector<CarFacet> &getFacets() const { return facets; }
  const std::vector<CarRendition> &getRenditions() const { return renditions; }

  // Reads the pixels of a bitmap, its rows without padding, or the bytes of
  // data; for colors and icon sizes, their record in the file. 'decoded' is
  // false for what is not supported: pixels in chunks or with another
  // compression than those of CarCompression, vector images, and links to an
  // atlas. 'data' is then the content as it is stored. Of such pixels only the
  // envelope and the lengths of the chunks are checked.
  bool readData(const CarRendition &rendition, util::Bytes &data, bool &decoded,
                std::string &error) const;

private:
  bool readVariable(const char *name, util::Bytes &data,
                    std::string &error) const;
  bool readTree(const char *name, archive::BomTree &tree,
                std::string &error) const;
  bool readMetadata(std::string &error);
  bool readHeader(uint32_t &count, std::string &error) const;
  bool readFormat(std::string &error);
  bool readRenditions(uint32_t count, std::string &error);
  bool checkFormat(std::string &error) const;
  bool readAppearances(std::string &error);
  bool readFacets(std::string &error);
  bool checkIdentifiers(std::string &error) const;
  bool readMasks(std::string &error);
  bool checkIcons(std::string &error) const;

  const archive::Source &source;
  archive::BomStoreReader store;
  CarMetadata metadata;
  std::vector<uint16_t> format;
  std::vector<std::pair<std::string, uint16_t>> appearances;
  std::vector<CarFacet> facets;
  std::vector<CarRendition> renditions;
};

// Describes the whole file as text, one line for each rendition, with a hash of
// its data ("data="), or of the content as it is stored if it cannot be decoded
// ("stored="). The lines are the same as those of tests/scripts/car-check.py.
// Fails if readData() fails, so damage in content that is not decoded only
// shows as another hash.
bool dumpCar(const CarReader &reader, std::string &text, std::string &error);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_CAR_READER_H
