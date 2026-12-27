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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "compile/images.h"

#include <cstring>
#include <set>

#include "common/base/util/text.h"
#include "common/formats/image/bitmap-ops.h"
#include "common/formats/image/color-profile.h"
#include "common/formats/image/jpeg-info.h"
#include "common/formats/image/png.h"
#include "compile/slicing.h"

namespace compile {
namespace {

using resources::CatalogEntry;
using resources::CatalogSet;

// The name of the file in a rendition, cut to what fits at a character.
std::string getRenditionName(const std::string &filename) {
  size_t length = filename.size();
  if (length > image::MaxCarRenditionName) {
    length = image::MaxCarRenditionName;
    while (length && (filename[length] & 0xc0) == 0x80)
      --length;
  }
  return filename.substr(0, length);
}

bool isPng(const util::Bytes &data) {
  return data.size() >= 8 && !std::memcmp(data.data(), "\x89PNG\r\n\x1a\n", 8);
}

bool isJpeg(const util::Bytes &data) {
  return data.size() >= 3 && data[0] == 0xff && data[1] == 0xd8 &&
         data[2] == 0xff;
}

struct Image {
  Image(Context &context, image::CarWriter &writer, const CatalogSet &set,
        std::vector<LooseFile> &loose)
      : context(context), writer(writer), set(set), loose(loose) {}

  Context &context;
  image::CarWriter &writer;
  const CatalogSet &set;
  std::vector<LooseFile> &loose;
  size_t renditions = 0;

  std::string describe(const CatalogEntry &entry) const {
    return "The file \"" + util::escape(entry.filename) +
           "\" of the image set \"" + util::escape(set.name) + "\"";
  }

  void warn(const std::string &text) {
    context.warn(set, text, "Unsupported Configuration");
  }

  image::CarIntent getIntent() const {
    return set.templateIntent == "template"   ? image::CAR_TEMPLATE
           : set.templateIntent == "original" ? image::CAR_ORIGINAL
                                              : image::CAR_AUTOMATIC;
  }

  bool getSlicing(const CatalogEntry &entry, uint32_t width, uint32_t height,
                  Slicing &slicing) {
    slicing = Slicing();
    slicing.horizontal = {0, width, 0, width};
    slicing.vertical = {0, height, 0, height};
    if (!entry.hasResizing)
      return true;

    std::string error;
    if (!readSlicing(entry.resizing, width, height, slicing, error)) {
      context.unsupported(set, describe(entry) + " has " + error + ".");
      return false;
    }
    if (slicing.clipped)
      warn(describe(entry) + " is too small for the center of the resizing, "
                             "which is made smaller.");
    if (context.isMac() && context.options.targetMajor == 10 &&
        context.options.targetMinor < 10)
      warn("Resizable images are not available for versions of OS X prior to "
           "10.10.");
    return true;
  }

  void check(bool added, const std::string &error) {
    if (added)
      ++renditions;
    else
      context.fail(set, error);
  }

  void addPng(const Choice &choice, const util::Bytes &data,
              image::ColorTarget target) {
    const CatalogEntry &entry = *choice.entry;
    image::PngImage png;
    image::ColorProfile profile;
    image::ColorOutput output;
    bool converted = false;
    std::string error;
    const auto refuse = [&] {
      context.unsupported(set, describe(entry) + " cannot be read: " + error +
                                   ".");
    };

    // An image over the limits of one image is left to the decoder.
    uint32_t width = 0, height = 0;
    if (image::readPngSize(data.data(), data.size(), width, height) &&
        image::isImageSizeAllowed(width, height, 4, false) &&
        !context.countPixels(set, entry, width, height))
      return;

    if (!image::decodePng(data.data(), data.size(), png, error))
      return refuse();
    const bool gray = png.colorType == image::PNG_GRAY ||
                      png.colorType == image::PNG_GRAY_ALPHA;
    if (!image::getPngColorProfile(png.color, gray, profile, error) ||
        !image::convertColors(png.bitmap, profile, target, output, converted,
                              error))
      return refuse();

    if (png.depth == 16)
      warn(describe(entry) + " has 16 bits per sample and is stored with 8.");
    if (converted)
      warn(describe(entry) + " has the colors of an " + profile.source +
           " and is converted to sRGB.");

    Slicing slicing;
    if (!getSlicing(entry, png.width, png.height, slicing))
      return;

    image::CarBitmap bitmap;
    bitmap.fileName = getRenditionName(entry.filename);
    bitmap.width = slicing.horizontal.length();
    bitmap.height = slicing.vertical.length();
    bitmap.format = output == image::OUTPUT_DISPLAY_P3 ? image::CAR_BGRA8_P3
                                                       : image::CAR_BGRA8;
    bitmap.pixels = image::toPremultipliedBgra(png.bitmap);
    if (slicing.layout != image::CAR_UNSLICED)
      bitmap.pixels = cutPixels(bitmap.pixels, 4, slicing);
    bitmap.intent = getIntent();
    bitmap.compression = image::CAR_GZIP;

    check(writer.addBitmap(set.name, choice.key, bitmap, slicing.getParts(),
                           error),
          error);
  }

  void addJpeg(const Choice &choice, util::Bytes &data) {
    const CatalogEntry &entry = *choice.entry;
    image::JpegInfo info;
    std::string error;
    if (!image::readJpegInfo(data.data(), data.size(), info, error)) {
      context.unsupported(set, describe(entry) + " cannot be read: " + error +
                                   ".");
      return;
    }

    if (isLooseJpeg(entry)) {
      addLooseFile(context, set, entry, getLooseName(choice), data, loose);
      return;
    }

    Slicing slicing;
    if (!getSlicing(entry, info.width, info.height, slicing))
      return;

    image::CarJpeg jpeg;
    jpeg.fileName = getRenditionName(entry.filename);
    jpeg.width = info.width;
    jpeg.height = info.height;
    jpeg.orientation = info.orientation ? info.orientation : 1;
    jpeg.intent = getIntent();
    jpeg.data = std::move(data);
    check(writer.addJpeg(set.name, choice.key, jpeg, slicing.getParts(), error),
          error);
  }

  std::string getLooseName(const Choice &choice) const {
    const auto scale = choice.key.find(image::CAR_SCALE);
    return set.name +
           (scale != choice.key.end() && scale->second > 1
                ? "@" + std::to_string(scale->second) + "x"
                : std::string()) +
           ".jpg";
  }

  // macOS before 10.10 loads JPEG only from a file of its own.
  bool isLooseJpeg(const CatalogEntry &entry) const {
    return context.isMac() && context.options.targetMajor == 10 &&
           context.options.targetMinor < 10 && !entry.hasResizing;
  }

  void add(const Choice &choice, image::ColorTarget target) {
    const CatalogEntry &entry = *choice.entry;
    // A run that fails removes the file of an earlier one, so the name is
    // noted before the file is read.
    const size_t dot = entry.filename.rfind('.');
    if (dot != std::string::npos && isLooseJpeg(entry)) {
      const std::string extension =
          util::asciiLower(entry.filename.substr(dot + 1));
      if (extension == "jpg" || extension == "jpeg")
        context.looseNames.insert(getLooseName(choice));
    }

    util::Bytes data;
    if (!context.readFile(set, entry, data))
      return;

    if (isPng(data))
      addPng(choice, data, target);
    else if (isJpeg(data))
      addJpeg(choice, data);
    else
      context.unsupported(set, describe(entry) +
                                   " is neither a PNG nor a JPEG file, the "
                                   "formats that are supported.");
  }
};

} // unnamed namespace

bool addLooseFile(Context &context, const CatalogSet &set,
                  const CatalogEntry &entry, const std::string &name,
                  util::Bytes &data, std::vector<LooseFile> &loose) {
  const std::string refusal =
      "The file \"" + util::escape(entry.filename) + "\" of \"" +
      util::escape(set.name) + "\" cannot be written next to Assets.car as \"" +
      util::escape(name) + "\"";
  if (name.find('/') != std::string::npos) {
    context.unsupported(set, refusal + ".");
    return false;
  }
  for (const LooseFile &file : loose) {
    if (file.name != name)
      continue;
    // As the copies of an entry without a direction or for sRGB.
    if (file.data == data)
      return true;
    context.unsupported(set, refusal + ", which has the file \"" +
                                 util::escape(file.source) + "\".");
    return false;
  }
  context.looseNames.insert(name);
  loose.push_back({name, std::move(data), entry.filename});
  return true;
}

size_t addImages(Context &context, image::CarWriter &writer,
                 const CatalogSet &set, const std::vector<Choice> &choices,
                 std::vector<LooseFile> &loose) {
  Image images(context, writer, set, loose);

  if (set.compressionType == "lossy")
    images.warn("The image set \"" + util::escape(set.name) +
                "\" asks for lossy compression; its images are stored "
                "without loss.");

  // The copy for macOS before 10.12 has the direction 0.
  const auto withoutZero = [](image::CarKey key) {
    const auto direction = key.find(image::CAR_DIRECTION);
    if (direction != key.end() && !direction->second)
      key.erase(direction);
    return key;
  };
  std::set<image::CarKey> keys;
  for (const Choice &choice : choices)
    keys.insert(withoutZero(choice.key));

  for (const Choice &choice : choices) {
    // Catalyst has no gamut, so its Display P3 images are converted.
    images.add(choice, context.profile == image::CAR_CATALYST &&
                               choice.entry->displayGamut == "display-P3"
                           ? image::TARGET_SRGB
                           : image::TARGET_KEEP_P3);

    // An image for Display P3 only has a copy in sRGB, too.
    image::CarKey plain = choice.key;
    if (plain.erase(image::CAR_GAMUT) && !keys.count(withoutZero(plain)))
      images.add({choice.entry, plain}, image::TARGET_SRGB);
  }

  return images.renditions;
}

} // namespace compile
