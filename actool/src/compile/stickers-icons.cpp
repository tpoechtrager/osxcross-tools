/***********************************************************************
 *  OSXCross actool                                                    *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "compile/stickers-icons.h"

#include <algorithm>
#include <map>

#include "common/base/util/text.h"
#include "common/formats/image/bitmap-ops.h"
#include "compile/decode.h"
#include "compile/images.h"

namespace compile {
namespace {

using resources::CatalogEntry;
using resources::CatalogSet;

// The value of CAR_IDIOM of the store icon.
const uint16_t MarketingIdiom = 6;

// The places that Apple's actool 27.3 takes; an entry elsewhere is unassigned.
// The order of those of the extension is that of CFBundleIconFiles.
enum PlaceID {
  PHONE_60_2X,
  PHONE_60_3X,
  PAD_67,
  PAD_74,
  MESSAGES_27_2X,
  MESSAGES_27_3X,
  MESSAGES_32_2X,
  MESSAGES_32_3X,
  PHONE_29_2X,
  PHONE_29_3X,
  PAD_29,
  STORE_SQUARE,
  STORE_WIDE,
  PLACE_COUNT
};

struct Place {
  const char *idiom, *size, *platform;
  unsigned scale, width, height;
};

const Place Places[PLACE_COUNT] = {
    {"iphone", "60x45", "", 2, 120, 90},
    {"iphone", "60x45", "", 3, 180, 135},
    {"ipad", "67x50", "", 2, 134, 100},
    {"ipad", "74x55", "", 2, 148, 110},
    {"universal", "27x20", "ios", 2, 54, 40},
    {"universal", "27x20", "ios", 3, 81, 60},
    {"universal", "32x24", "ios", 2, 64, 48},
    {"universal", "32x24", "ios", 3, 96, 72},
    {"iphone", "29x29", "", 2, 58, 58},
    {"iphone", "29x29", "", 3, 87, 87},
    {"ipad", "29x29", "", 2, 58, 58},
    {"ios-marketing", "1024x1024", "", 1, 1024, 1024},
    {"ios-marketing", "1024x768", "ios", 1, 1024, 768}};

// The PNG files of the app that holds the extension which are scaled from one
// of its 29 point icons.
struct Scaled {
  const char *name;
  double points;
  unsigned scale;
};

const Scaled ScaledFiles[] = {
    {"20x20@2x", 20, 2},        {"20x20@2x~ipad", 20, 2},
    {"20x20@3x", 20, 3},        {"40x40@2x", 40, 2},
    {"40x40@2x~ipad", 40, 2},   {"40x40@3x", 40, 3},
    {"60x60@2x", 60, 2},        {"60x60@3x", 60, 3},
    {"76x76@2x~ipad", 76, 2},   {"83.5x83.5@2x~ipad", 83.5, 2}};

enum Role { NO_ROLE, EXTENSION_ROLE, HOST_ROLE };

Role getRole(const program::Options &options) {
  if (options.stickersRole == "extension")
    return EXTENSION_ROLE;
  if (options.stickersRole == "host-app")
    return HOST_ROLE;
  const std::string &type = options.productType;
  if (type == "com.apple.product-type.app-extension.messages")
    return EXTENSION_ROLE;
  return type == "com.apple.product-type.application.messages" ? HOST_ROLE
                                                               : NO_ROLE;
}

std::string getPlaceName(const Place &place) {
  return std::string(place.size) + "@" + std::to_string(place.scale) + "x";
}

// The name of the file of the extension, or of a copied 29 point icon.
std::string getFileName(const std::string &name, PlaceID id) {
  return name + getPlaceName(Places[id]) + (id == PAD_29 ? "~ipad" : "") +
         ".png";
}

struct Image {
  const CatalogEntry *entry = nullptr;
  util::Bytes data;
  image::PngImage png;
  image::ColorProfile profile;
};

struct StickersIcon {
  Context &context;
  image::CarWriter &writer;
  const CatalogSet &set;
  Image images[PLACE_COUNT];

  std::string describeSet() const {
    return "The stickers icon set \"" + util::escape(set.name) + "\"";
  }

  std::string describe(const CatalogEntry &entry) const {
    return "The file \"" + util::escape(entry.filename) +
           "\" of the stickers icon set \"" + util::escape(set.name) + "\"";
  }

  // Puts each entry into its place. Appearances count for nothing. Of two
  // entries of a place, the one whose file name comes first is used.
  void classify(const std::vector<size_t> &omitted, unsigned unassigned) {
    for (const CatalogEntry &entry : set.entries) {
      if (std::find(omitted.begin(), omitted.end(), entry.index) !=
          omitted.end())
        continue;
      if (entry.unassigned || !entry.locale.empty() || !entry.role.empty() ||
          !entry.subtype.empty()) {
        ++unassigned;
        continue;
      }
      if (!entry.languageDirection.empty()) {
        context.unsupported(set, describeSet() +
                                     " has an icon for a language direction.");
        continue;
      }
      const Place *place = std::find_if(
          Places, Places + PLACE_COUNT, [&](const Place &p) {
            return entry.idiom == p.idiom && entry.size == p.size &&
                   entry.platform == p.platform &&
                   std::max(entry.scale, 1) == static_cast<int>(p.scale);
          });
      if (place == Places + PLACE_COUNT) {
        ++unassigned;
        continue;
      }
      if (entry.fileStatus != resources::ENTRY_FILE_FOUND)
        continue;
      const CatalogEntry *&used = images[place - Places].entry;
      if (used)
        ++unassigned;
      if (!used || entry.filename < used->filename)
        used = &entry;
    }

    if (unassigned)
      context.warn(set,
                   describeSet() + " has " +
                       (unassigned == 1 ? std::string("an unassigned child.")
                                        : std::to_string(unassigned) +
                                              " unassigned children."),
                   "Ambiguous Content");
  }

  bool hasEntries() const {
    return std::any_of(images, images + PLACE_COUNT,
                       [](const Image &image) { return image.entry; });
  }

  // Reads and decodes the image of a place. False, after a message, if there
  // is none that can be used.
  bool load(PlaceID id) {
    Image &image = images[id];
    const Place &place = Places[id];
    if (!image.entry)
      return false;
    const CatalogEntry &entry = *image.entry;
    image.entry = nullptr;
    if (!context.readFile(set, entry, image.data))
      return false;
    if (!isPng(image.data)) {
      context.unsupported(set, describe(entry) + " is not a PNG file.");
      return false;
    }
    uint32_t width = 0, height = 0;
    // A file without a size is left to the decoder, which says why.
    if (image::readPngSize(image.data.data(), image.data.size(), width,
                           height) &&
        (width != place.width || height != place.height)) {
      context.warn(set,
                   util::escape(set.name) + "." + util::escape(set.suffix) +
                       "/" + util::escape(entry.filename) + " is " +
                       std::to_string(width) + "x" + std::to_string(height) +
                       " but should be " + std::to_string(place.width) + "x" +
                       std::to_string(place.height) + ".",
                   "Invalid Content");
      return false;
    }
    if (!decodeSetPng(context, set, entry, image.data, describe(entry),
                      image.png, image.profile))
      return false;
    image.entry = &entry;
    return true;
  }

  // Adds the store icon to Assets.car.
  bool addCarImage(const Image &image) {
    image::Bitmap copy = image.png.bitmap;
    image::ColorOutput output;
    if (!convertSetColors(context, set, describe(*image.entry),
                          image.png.depth, image.profile,
                          image::TARGET_KEEP_P3, copy, output))
      return false;

    image::CarBitmap bitmap;
    bitmap.fileName = getRenditionName(image.entry->filename);
    bitmap.width = image.png.width;
    bitmap.height = image.png.height;
    bitmap.format = output == image::OUTPUT_DISPLAY_P3 ? image::CAR_BGRA8_P3
                                                       : image::CAR_BGRA8;
    bitmap.pixels = image::toPremultipliedBgra(copy);
    bitmap.intent = image::CAR_ORIGINAL;
    bitmap.compression = image::CAR_GZIP;

    image::CarKey key;
    key[image::CAR_SCALE] = 1;
    key[image::CAR_IDIOM] = MarketingIdiom;
    std::string error;
    if (writer.addBitmap(set.name, key, bitmap, error))
      return true;
    context.fail(set, error);
    return false;
  }

  // A file of the app that holds the extension, scaled from 'image'.
  bool scale(const Image &image, const Scaled &file, util::Bytes &png) {
    image::Bitmap source = image.png.bitmap;
    image::ColorOutput ignored;
    if (!convertSetColors(context, set, describe(*image.entry),
                          image.png.depth, image.profile, image::TARGET_SRGB,
                          source, ignored))
      return false;
    source = image::toPremultipliedRoundTrip(source);
    const uint32_t pixels =
        static_cast<uint32_t>(file.points * file.scale + 0.5);
    image::Bitmap scaled;
    std::string error;
    if (!image::scaleImage(source, pixels, pixels, scaled, error) ||
        !image::encodePng(image::toPremultipliedRoundTrip(scaled),
                          image::PNG_ENCODE_SRGB, png, error)) {
      context.fail(set, describe(*image.entry) + ": " + error + ".");
      return false;
    }
    return true;
  }
};

plist::Value makeIcons(const std::vector<std::string> &files) {
  plist::Value list = plist::makeArray();
  for (const std::string &file : files)
    list.append(plist::makeString(file));
  plist::Value primary = plist::makeDict();
  primary.set("CFBundleIconFiles", list);
  plist::Value icons = plist::makeDict();
  icons.set("CFBundlePrimaryIcon", primary);
  return icons;
}

} // unnamed namespace

std::vector<std::string> getStickersIconFileNames(const Context &context,
                                                  const std::string &name) {
  std::vector<std::string> names;
  if (context.profile != image::CAR_IOS || name.empty() ||
      name.find('/') != std::string::npos)
    return names;
  for (int id = 0; id < STORE_SQUARE; ++id)
    names.push_back(getFileName(name, static_cast<PlaceID>(id)));
  for (const Scaled &file : ScaledFiles)
    names.push_back(name + file.name + ".png");
  return names;
}

size_t addStickersIcon(Context &context, image::CarWriter &writer,
                       const CatalogSet &set,
                       const std::vector<size_t> &omitted,
                       unsigned unassignedFiles, std::vector<LooseFile> &loose,
                       plist::Value &partialPlist) {
  StickersIcon icon = {context, writer, set, {}};
  if (context.profile != image::CAR_IOS)
    return 0;
  if (set.name.find('/') != std::string::npos) {
    context.unsupported(set, icon.describeSet() + " has a namespace, which "
                                                  "names of app icons cannot "
                                                  "have here.");
    return 0;
  }

  icon.classify(omitted, unassignedFiles);
  // actool says nothing about a set without a file in one of its places.
  if (!icon.hasEntries())
    return 0;

  const Role role = getRole(context.options);
  // The app takes the square store icon and the extension the wide one.
  // Without a role, the square one goes into Assets.car if there is one.
  const bool square = role != EXTENSION_ROLE && icon.load(STORE_SQUARE);
  const bool wide = role != HOST_ROLE && icon.load(STORE_WIDE);
  const PlaceID store = square ? STORE_SQUARE : STORE_WIDE;
  const bool stored =
      (square || wide) && icon.addCarImage(icon.images[store]);
  if (stored && wide)
    partialPlist.set("MSMessagesExtensionStoreIconName",
                     plist::makeString(set.name));

  const size_t before = loose.size();
  if (role == EXTENSION_ROLE) {
    std::vector<std::string> files;
    for (int i = 0; i < PHONE_29_2X; ++i) {
      const PlaceID id = static_cast<PlaceID>(i);
      if (!icon.load(id) ||
          !addLooseFile(context, set, *icon.images[id].entry,
                        getFileName(set.name, id), icon.images[id].data, loose))
        continue;
      // One name for both scales of a size.
      const std::string base = set.name + Places[id].size;
      if (files.empty() || files.back() != base)
        files.push_back(base);
    }
    if (!files.empty())
      partialPlist.set("CFBundleIcons", makeIcons(files));
  } else if (role == HOST_ROLE) {
    bool usable[PLACE_COUNT] = {};
    for (PlaceID id : {PHONE_29_2X, PHONE_29_3X, PAD_29})
      usable[id] = icon.load(id);
    // actool scales the other sizes from one of the images.
    const PlaceID source = usable[PAD_29]        ? PAD_29
                           : usable[PHONE_29_2X] ? PHONE_29_2X
                                                 : PHONE_29_3X;
    if (usable[source]) {
      for (const Scaled &file : ScaledFiles) {
        util::Bytes png;
        if (icon.scale(icon.images[source], file, png))
          addLooseFile(context, set, *icon.images[source].entry,
                       set.name + file.name + ".png", png, loose);
      }
    }
    // addLooseFile() takes the data.
    for (PlaceID id : {PHONE_29_2X, PHONE_29_3X, PAD_29})
      if (usable[id])
        addLooseFile(context, set, *icon.images[id].entry,
                     getFileName(set.name, id), icon.images[id].data, loose);
    const std::vector<std::string> files = {set.name + "29x29"};
    if (usable[PHONE_29_2X] || usable[PHONE_29_3X])
      partialPlist.set("CFBundleIcons", makeIcons(files));
    if (usable[PAD_29])
      partialPlist.set("CFBundleIcons~ipad", makeIcons(files));
  }

  if (role == NO_ROLE ? !stored : loose.size() == before)
    context.fail(set, std::string("The stickers icon set") +
                          (role == NO_ROLE ? ", app icon set, or icon stack"
                                           : " or app icon set") +
                          " named \"" + util::escape(set.name) +
                          "\" did not have any applicable content.");
  return stored ? 1 : 0;
}

} // namespace compile
