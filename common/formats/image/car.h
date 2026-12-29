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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_CAR_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_CAR_H

// Writes compiled asset catalogs (Assets.car). The file is a BOMStore
// (archive/bom-store.h) with a tree of renditions: one color, bitmap, file or
// list of icon sizes each. The key of a rendition is a list of numbers, the
// attributes, such as the scale and the appearance. The facets give the asset
// names their identifiers.
//
// The layout and the numbers were measured with files of actool of Xcode 27.3
// for macOS, iOS and Mac Catalyst. An attribute or a value whose encoding was
// not measured is refused. Not supported: atlases, vector images, HEIF data and
// layered icons.

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/compress/sink.h"

namespace image {

// What a catalog is compiled for. The key format, the names of the appearances
// and the platform in the metadata depend on it.
enum CarProfile { CAR_MACOS, CAR_IOS, CAR_CATALYST };

// The numbers of the attributes in the key format.
enum CarAttribute {
  CAR_ELEMENT = 1,
  CAR_PART = 2,
  CAR_SIZE = 3,
  CAR_DIRECTION = 4, // 4 right to left, 5 left to right
  CAR_APPEARANCE = 7,
  CAR_DIMENSION1 = 8,
  CAR_DIMENSION2 = 9, // the index of an icon size
  CAR_LAYER = 11,
  CAR_SCALE = 12,
  CAR_LOCALIZATION = 13,
  CAR_IDIOM = 15,       // 0 any, 1 phone, 2 pad, 4 CarPlay, 6 marketing
  CAR_SUBTYPE = 16,     // 1792 for the large size of phone icons
  CAR_IDENTIFIER = 17,  // of the facet
  CAR_WIDTH_CLASS = 20, // 1 compact, 2 regular
  CAR_HEIGHT_CLASS = 21,
  CAR_MEMORY = 22,   // the memory class, iOS and Mac Catalyst
  CAR_GRAPHICS = 23, // the graphics class, iOS
  CAR_GAMUT = 24, // 0 sRGB, 1 Display P3
  CAR_TARGET = 25
};

// The attributes of a rendition that are not 0.
typedef std::map<uint16_t, uint16_t> CarKey;

// The appearances of a profile with their names in the file.
const std::vector<std::pair<std::string, uint16_t>> &
getCarAppearances(CarProfile profile);

enum CarColorSpace {
  CAR_SRGB = 1,
  CAR_GRAY = 2, // gamma 2.2
  CAR_DISPLAY_P3 = 3,
  CAR_EXTENDED_SRGB = 4,
  CAR_EXTENDED_LINEAR_SRGB = 5,
  CAR_EXTENDED_GRAY = 6
};

struct CarColor {
  CarColorSpace space;
  // Red, green and blue or the gray value, then alpha from 0 to 1.
  std::vector<double> components;
  std::string systemName; // such as "labelColor", or empty
};

// All pixels are premultiplied with their alpha.
enum CarPixelFormat {
  CAR_BGRA8,          // sRGB
  CAR_GRAY_ALPHA8,    // CAR_GRAY
  CAR_RGBA_HALF,      // CAR_EXTENDED_SRGB, 16-bit floats, little-endian
  CAR_GRAY_ALPHA_HALF, // CAR_EXTENDED_GRAY
  CAR_BGRA8_P3         // CAR_DISPLAY_P3
};

size_t getCarPixelSize(CarPixelFormat format);

enum CarIntent { CAR_ORIGINAL = 0, CAR_TEMPLATE = 1, CAR_AUTOMATIC = 2 };

// The envelope of the pixels has the number of its compression.
enum CarCompression {
  CAR_UNCOMPRESSED = 0,
  CAR_GZIP = 2 // without compression if that is not larger
};

struct CarBitmap {
  std::string fileName; // of the source, at most 127 bytes
  uint32_t width;       // in pixels
  uint32_t height;
  CarPixelFormat format;
  util::Bytes pixels; // rows from the top, without padding
  CarIntent intent;   // icons take only CAR_ORIGINAL
  CarCompression compression;
};

// A part of a sliced image: its left edge, its bottom edge counted from the
// bottom of the image, its width and its height.
struct CarRect {
  uint32_t x, y, width, height;
};

// The layouts of sliced images. Three parts are listed from left to right or
// from top to bottom, nine parts row by row from the top.
enum CarLayout {
  CAR_UNSLICED = 0,
  CAR_HORIZONTAL_TILE = 20,
  CAR_HORIZONTAL_STRETCH = 21,
  CAR_VERTICAL_TILE = 23,
  CAR_VERTICAL_STRETCH = 24,
  CAR_NINE_TILE = 30,
  CAR_NINE_STRETCH = 31
};

struct CarSlicing {
  CarLayout layout;           // CAR_UNSLICED: the other members are not used
  std::vector<CarRect> parts; // 3 or 9, inside of the size
  uint32_t width;             // of the sliced image: that of the bitmap, or
  uint32_t height;            // what a JPEG image is cut to
};

// A JPEG file, which is stored as it is.
struct CarJpeg {
  std::string fileName; // of the source, at most 127 bytes
  util::Bytes data;
  uint32_t width; // in pixels, before the orientation
  uint32_t height;
  uint16_t orientation; // of Exif, 1 to 8
  CarIntent intent;
};

struct CarData {
  util::Bytes data;
  std::string type; // a uniform type identifier, such as "public.json"
};

// An icon of one size in points and the CAR_DIMENSION2 of its bitmaps.
struct CarIconSize {
  uint32_t width;
  uint32_t height;
  uint16_t index; // from 1
};

struct CarOptions {
  CarProfile profile;
  std::string deploymentTarget; // such as "11.0"
  std::string producer;         // the program and its version
  std::string thinning;         // the arguments for thinning, or empty
};

const uint32_t MaxCarDimension = 32768;
const uint64_t MaxCarPixels = 64000000;
const uint64_t MaxCarBitmapSize = 256u << 20;
const size_t MaxCarRenditionName = 127; // bytes
// Of a whole file; a reader allocates its tables by their sizes in it.
const uint64_t MaxCarFileSize = 1u << 30;

class CarWriter {
public:
  explicit CarWriter(const CarOptions &options);

  // Each function adds one rendition of the asset 'name'. An asset has either
  // colors, images, data or icons; colors and images can share a name, as in
  // actool. 'key' has the attributes that select the
  // rendition: neither CAR_ELEMENT, CAR_PART nor CAR_IDENTIFIER, and CAR_SCALE
  // only for bitmaps, which need it. The bytes are encoded at once and kept in
  // memory. If a function fails, nothing was added. A bitmap or JPEG image
  // whose 'key' has CAR_DIRECTION with the value 0 is marked as directed
  // without the attribute, as the copy that actool adds for macOS before 10.12.
  // A locale that keys name with CAR_LOCALIZATION. 'value' is its number.
  bool addLocalization(const std::string &locale, uint16_t &value,
                       std::string &error);
  bool addColor(const std::string &name, const CarKey &key,
                const CarColor &color, std::string &error);
  bool addBitmap(const std::string &name, const CarKey &key,
                 const CarBitmap &bitmap, std::string &error);
  bool addBitmap(const std::string &name, const CarKey &key,
                 const CarBitmap &bitmap, const CarSlicing &slicing,
                 std::string &error);
  // An image of 'slicing' is not cut: it has all of its pixels, and the parts
  // are those of the cut image.
  bool addJpeg(const std::string &name, const CarKey &key, const CarJpeg &jpeg,
               const CarSlicing &slicing, std::string &error);
  bool addData(const std::string &name, const CarKey &key, const CarData &data,
               std::string &error);
  // The CAR_DIMENSION2 of 'key' is the index of the size.
  bool addIcon(const std::string &name, const CarKey &key,
               const CarBitmap &bitmap, std::string &error);
  // The sizes of the icons of one CAR_IDIOM and CAR_SUBTYPE, the only
  // attributes that 'key' can have. Each size needs at least one icon with the
  // same two attributes, and each icon its size.
  bool addIconSizes(const std::string &name, const CarKey &key,
                    const std::vector<CarIconSize> &sizes, std::string &error);

  // Writes the file. Its bytes do not depend on the order of the calls above.
  // Fails without renditions, for two renditions with the same key and for
  // icons and sizes that do not match.
  bool write(compress::Sink &output, std::string &error) const;

private:
  enum Kind { COLOR, BITMAP, DATA, ICON };

  struct Rendition {
    std::string asset; // in NFC
    CarKey key;        // without the identifier
    util::Bytes bytes;
    uint32_t width; // of a bitmap
    uint32_t height;
    std::vector<CarIconSize> sizes;
  };

  bool checkAsset(const std::string &name, Kind kind, std::string &asset,
                  std::string &error) const;
  bool checkKey(const CarKey &key, const std::vector<uint16_t> &allowed,
                std::string &error) const;
  bool encodeBitmap(const CarKey &key, const CarBitmap &bitmap,
                    const CarSlicing &slicing, util::Bytes &bytes,
                    std::string &error) const;
  bool addPixels(const std::string &name, Kind kind, const CarKey &key,
                 const CarBitmap &bitmap, const CarSlicing &slicing,
                 std::string &error);
  void add(Kind kind, uint16_t part, Rendition &rendition);
  bool checkIcons(std::string &error) const;

  CarOptions options;
  std::map<std::string, unsigned> assets; // a bit for each Kind
  std::vector<Rendition> renditions;
  std::map<uint16_t, std::string> localizations; // in NFD, by their numbers
};

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_CAR_H
