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

#include "compile/icons.h"

#include <algorithm>
#include <map>
#include <set>

#include "common/base/util/text.h"
#include "common/formats/image/bitmap-ops.h"
#include "common/formats/resources/icns.h"
#include "compile/decode.h"
#include "compile/images.h"

namespace compile {
namespace {

using resources::CatalogEntry;
using resources::CatalogSet;

// The values of CAR_IDIOM.
const uint16_t AnyIdiom = 0;
const uint16_t PhoneIdiom = 1;
const uint16_t PadIdiom = 2;
const uint16_t CarIdiom = 4;
const uint16_t MarketingIdiom = 6;
// The subtype under which the 60 point icon of 3x is stored again, as an icon
// of 90 points and 2x.
const uint16_t LargePhone = 1792;
const unsigned DarkAppearance = 1;
const unsigned TintedAppearance = 10;
// The largest icons are 1024 pixels wide.
const double MaxPoints = 1024;

// One rendition of an icon.
struct Slot {
  const CatalogEntry *entry;
  uint16_t idiom;
  uint16_t subtype = 0;
  unsigned appearance;
  double points;
  unsigned scale;
  uint32_t pixels; // the width and the height that the file must have
  // Of an iOS image that stands for all sizes.
  bool single;
  bool wide = false; // of an entry for Display P3
  // The sRGB copy of an entry for Display P3 whose place has no other.
  bool copy = false;
};

// A file that is made from an icon: a PNG file or an element of .icns.
struct Derived {
  std::string name; // of the PNG file, or the type of the element
  double points;
  unsigned scale;
  const Slot *source;
};

// "16x16" or "83.5x83.5"; 0 for anything else.
double getPoints(const std::string &size) {
  const size_t x = size.find('x');
  if (x == std::string::npos || size.compare(0, x, size, x + 1,
                                             std::string::npos) != 0)
    return 0;

  double value = 0, unit = 1;
  bool point = false, digits = false;
  for (size_t i = 0; i < x && value <= MaxPoints; ++i) {
    if (size[i] == '.' && !point) {
      point = true;
      continue;
    }
    if (size[i] < '0' || size[i] > '9')
      return 0;
    digits = true;
    if (point)
      value += (size[i] - '0') * (unit /= 10);
    else
      value = value * 10 + (size[i] - '0');
  }
  return digits && value <= MaxPoints ? value : 0;
}

struct Icon {
  Icon(Context &context, image::CarWriter &writer, const CatalogSet &set)
      : context(context), writer(writer), set(set) {}

  Context &context;
  image::CarWriter &writer;
  const CatalogSet &set;
  std::vector<Slot> slots;
  unsigned unassigned = 0;
  bool macIgnored = false, appearanceIgnored = false;
  bool hasEmptyPlace = false;
  // The entries whose images could not be decoded.
  std::set<const CatalogEntry *> bad;
  bool leftOut = false; // something is not supported

  std::string describeSet() const {
    return (set.type == resources::SET_ICONSET ? "The icon set \""
                                               : "The app icon set \"") +
           util::escape(set.name) + "\"";
  }

  std::string describe(const CatalogEntry &entry) const {
    return "The file \"" + util::escape(entry.filename) + "\" of " +
           (set.type == resources::SET_ICONSET ? "the icon set \""
                                               : "the app icon set \"") +
           util::escape(set.name) + "\"";
  }

  void warn(const std::string &text, const char *type) {
    context.warn(set, text, type);
  }

  void unsupported(const std::string &what) {
    leftOut = true;
    context.unsupported(set, describeSet() + " has " + what + ".");
  }

  // Adds the slot of 'entry' for 'idiom' if the size and the scale make one.
  void addSlot(const CatalogEntry &entry, uint16_t idiom, unsigned appearance,
               bool single) {
    const double points = getPoints(entry.size);
    const unsigned scale = entry.scale ? static_cast<unsigned>(entry.scale) : 1;
    const double pixels = points * scale;
    if (points < 1 || scale > 3 || pixels > MaxPoints) {
      if (!entry.size.empty())
        unsupported("an icon of the size \"" + util::escape(entry.size) +
                    "\" with the scale " + std::to_string(scale));
      else
        ++unassigned;
      return;
    }
    Slot slot;
    slot.entry = &entry;
    slot.idiom = idiom;
    slot.appearance = appearance;
    slot.points = points;
    slot.scale = scale;
    slot.pixels = static_cast<uint32_t>(pixels + 0.5);
    slot.single = single;
    // Catalyst has no gamut; there the entry is as any other.
    slot.wide = context.profile != image::CAR_CATALYST && isDisplayP3(entry);
    slots.push_back(slot);
  }

  static bool isDisplayP3(const CatalogEntry &entry) {
    return entry.displayGamut == "display-P3";
  }

  void classifyMac(const CatalogEntry &entry) {
    if (entry.idiom != "mac") {
      if (entry.idiom.empty())
        ++unassigned;
      return;
    }
    if (!entry.appearances.empty())
      return unsupported("an icon for an appearance, which macOS icons do not "
                         "have here");
    if (!entry.subtype.empty() || !entry.role.empty())
      return unsupported("an icon with a subtype or a role");
    addSlot(entry, AnyIdiom, 0, false);
  }

  // CarPlay has one size, at 2x and 3x, without gamut and appearances.
  void classifyCar(const CatalogEntry &entry) {
    if (!entry.appearances.empty() || !entry.displayGamut.empty() ||
        getPoints(entry.size) != 60 || (entry.scale != 2 && entry.scale != 3)) {
      ++unassigned;
      return;
    }
    if (!entry.subtype.empty() || !entry.role.empty())
      return unsupported("an icon with a subtype or a role");
    addSlot(entry, CarIdiom, 0, false);
  }

  void classifyMobile(const CatalogEntry &entry) {
    const bool catalyst = context.profile == image::CAR_CATALYST;
    if (!entry.platform.empty() && entry.platform != "ios")
      return;

    const bool single = entry.idiom == "universal" && entry.platform == "ios";
    if (entry.idiom == "mac") {
      macIgnored = macIgnored || (catalyst && context.hasDevice("mac"));
      return;
    }
    if (entry.idiom == "car") {
      if (!catalyst)
        classifyCar(entry);
      return;
    }
    if (entry.idiom.empty() || (entry.idiom == "universal" && !single)) {
      ++unassigned;
      return;
    }
    // Catalyst apps have the iPad idiom.
    if (catalyst && entry.idiom == "iphone")
      return;
    if (!single && entry.idiom != "iphone" && entry.idiom != "ipad" &&
        entry.idiom != "ios-marketing")
      return;
    // As actool: the store icon has no gamut.
    if (entry.idiom == "ios-marketing" && !entry.displayGamut.empty()) {
      ++unassigned;
      return;
    }

    unsigned appearance = 0;
    for (const resources::CatalogAppearance &given : entry.appearances) {
      if (given.appearance == "luminosity" && given.value == "dark")
        appearance = DarkAppearance;
      else if (given.appearance == "luminosity" && given.value == "tinted")
        appearance = TintedAppearance;
      else
        return unsupported("an icon for an appearance that is not dark or "
                           "tinted");
    }
    // actool keeps only the plain icon for Catalyst.
    if (catalyst && appearance) {
      appearanceIgnored = true;
      return;
    }
    if (!entry.subtype.empty() || !entry.role.empty())
      return unsupported("an icon with a subtype or a role");

    if (!single) {
      addSlot(entry,
              entry.idiom == "iphone" ? PhoneIdiom
              : entry.idiom == "ipad" ? PadIdiom
                                      : MarketingIdiom,
              appearance, false);
      return;
    }
    // actool filters the single size by the devices, and not the other sets.
    if (!catalyst && context.hasDevice("iphone"))
      addSlot(entry, PhoneIdiom, appearance, true);
    if (context.hasDevice("ipad"))
      addSlot(entry, PadIdiom, appearance, true);
  }

  // Whether the entry is for the platform, whatever it holds.
  bool isPlace(const CatalogEntry &entry) const {
    if (context.isMac())
      return entry.idiom == "mac";
    return (entry.platform.empty() || entry.platform == "ios") &&
           (entry.idiom == "iphone" || entry.idiom == "ipad" ||
            entry.idiom == "ios-marketing" || entry.idiom == "universal");
  }

  void classify(const std::vector<size_t> &omitted) {
    for (const CatalogEntry &entry : set.entries) {
      if (std::find(omitted.begin(), omitted.end(), entry.index) !=
          omitted.end())
        continue;
      if (entry.unassigned) {
        ++unassigned;
        continue;
      }
      if (entry.fileStatus != resources::ENTRY_FILE_FOUND) {
        hasEmptyPlace |= isPlace(entry);
        continue;
      }
      // actool takes an entry with a locale for an unassigned child.
      if (!entry.locale.empty()) {
        ++unassigned;
        hasEmptyPlace |= isPlace(entry);
        continue;
      }
      if (isPlace(entry) && !entry.languageDirection.empty()) {
        unsupported("an icon for a language direction");
        continue;
      }
      if (context.isMac())
        classifyMac(entry);
      else
        classifyMobile(entry);
    }

    // One file for each place and gamut, the first by the bytes of the names.
    const auto place = [](const Slot &slot) {
      return std::make_pair(
          std::make_pair(slot.idiom, slot.appearance),
          std::make_pair(slot.points, slot.scale));
    };
    std::stable_sort(slots.begin(), slots.end(),
                     [&](const Slot &a, const Slot &b) {
                       if (place(a) != place(b))
                         return place(a) < place(b);
                       if (isDisplayP3(*a.entry) != isDisplayP3(*b.entry))
                         return !isDisplayP3(*a.entry);
                       return a.entry->filename < b.entry->filename;
                     });
    // Without a gamut, Catalyst passes over an entry for Display P3 quietly.
    std::vector<Slot> kept;
    for (const Slot &slot : slots) {
      if (kept.empty() || place(kept.back()) != place(slot) ||
          kept.back().wide != slot.wide)
        kept.push_back(slot);
      else if (isDisplayP3(*slot.entry) == isDisplayP3(*kept.back().entry))
        ++unassigned;
    }
    slots.swap(kept);
  }

  // Adds the sRGB copy of each entry for Display P3 that is alone.
  void addCopies() {
    std::vector<Slot> all;
    for (size_t i = 0; i < slots.size(); ++i) {
      Slot slot = slots[i];
      // The other entry of a place comes first.
      const bool alone =
          slot.wide && (!i || slots[i - 1].wide ||
                        slots[i - 1].idiom != slot.idiom ||
                        slots[i - 1].appearance != slot.appearance ||
                        slots[i - 1].points != slot.points ||
                        slots[i - 1].scale != slot.scale);
      if (alone) {
        slot.wide = false;
        slot.copy = true;
        all.push_back(slot);
      }
      all.push_back(slots[i]);
    }
    slots.swap(all);
  }

  // Whether the files next to Assets.car can be made from the slot.
  bool givesFiles(const Slot &slot) const {
    return !slot.wide && !(slot.copy && context.profile == image::CAR_IOS);
  }

  // Leaves out the files that are not PNG files of the size of their place.
  // 'files' gets those that are read.
  // The content of the files by their names: each is read once, however many
  // places use it.
  typedef std::map<std::string, util::Bytes> Files;

  void readFiles(Files &files) {
    std::set<std::string> bad;
    std::vector<Slot> kept;
    for (const Slot &slot : slots) {
      const CatalogEntry &entry = *slot.entry;
      if (bad.count(entry.filename))
        continue;
      auto found = files.find(entry.filename);
      if (found == files.end()) {
        util::Bytes data;
        if (!context.readFile(set, entry, data)) {
          bad.insert(entry.filename);
          continue;
        }
        if (!isPng(data)) {
          context.unsupported(set, describe(entry) + " is not a PNG file.");
          leftOut = true;
          bad.insert(entry.filename);
          continue;
        }
        found = files.insert(std::make_pair(entry.filename,
                                            std::move(data))).first;
      }

      uint32_t width = 0, height = 0;
      const util::Bytes &data = found->second;
      // A file without a size is left to the decoder, which says why.
      if (image::readPngSize(data.data(), data.size(), width, height) &&
          (width != slot.pixels || height != slot.pixels)) {
        const std::string size = std::to_string(slot.pixels);
        warn(util::escape(set.name) + "." + util::escape(set.suffix) + "/" +
                 util::escape(entry.filename) + " is " +
                 std::to_string(width) + "x" + std::to_string(height) +
                 " but should be " + size + "x" + size + ".",
             "Invalid Content");
        continue;
      }
      kept.push_back(slot);
    }
    slots.swap(kept);
    addCopies();

    // Phones of 3x have the 60 point icon a second time.
    const size_t count = slots.size();
    for (size_t i = 0; i < count; ++i) {
      Slot large = slots[i];
      if (large.idiom != PhoneIdiom || large.points != 60 || large.scale != 3)
        continue;
      large.subtype = LargePhone;
      large.points = 90;
      large.scale = 2;
      slots.push_back(large);
    }
  }

  bool addSource(const CatalogEntry &entry, const image::PngImage &png,
                 const image::ColorProfile &profile,
                 std::map<const CatalogEntry *, image::Bitmap> &sources) {
    image::Bitmap copy = png.bitmap;
    image::ColorOutput ignored;
    if (!convertSetColors(context, set, describe(entry), png.depth, profile,
                          image::TARGET_SRGB, copy, ignored))
      return false;
    sources[&entry] = image::toPremultipliedRoundTrip(copy);
    return true;
  }

  // Takes the places of the images that could not be decoded away, so that
  // they count for nothing, and returns the files that the others give. Their
  // sources are decoded, if they are not yet.
  std::vector<Derived>
  dropBad(const Files &files,
          std::map<const CatalogEntry *, image::Bitmap> &sources) {
    for (;;) {
      slots.erase(std::remove_if(slots.begin(), slots.end(),
                                 [&](const Slot &slot) {
                                   return bad.count(slot.entry) != 0;
                                 }),
                  slots.end());
      std::vector<Derived> derived = getDerived();
      const size_t dropped = bad.size();

      for (const Derived &file : derived) {
        const CatalogEntry &entry = *file.source->entry;
        if (sources.count(&entry) || bad.count(&entry))
          continue;
        image::PngImage png;
        image::ColorProfile profile;
        if (!decodeSetPng(context, set, entry, files.at(entry.filename),
                          describe(entry), png, profile) ||
            !addSource(entry, png, profile, sources))
          bad.insert(&entry);
      }

      if (bad.size() == dropped)
        return derived;
    }
  }

  // Writes the renditions. 'sources' gets the pixels of the slots that files
  // are derived from, in sRGB and with straight alpha.
  size_t addRenditions(
      const Files &files,
      const std::set<const CatalogEntry *> &wanted,
      std::map<const CatalogEntry *, image::Bitmap> &sources) {
    // The number of a size is its place among all sizes of the set.
    std::set<double> points;
    for (const Slot &slot : slots)
      points.insert(slot.points);
    if (points.size() > 31) {
      unsupported("more than 31 sizes");
      return 0;
    }
    const auto getIndex = [&](double size) {
      return static_cast<uint16_t>(
          std::distance(points.begin(), points.find(size)) + 1);
    };

    std::map<const CatalogEntry *, std::vector<const Slot *>> byEntry;
    for (const Slot &slot : slots)
      byEntry[slot.entry].push_back(&slot);

    size_t renditions = 0;
    // The sizes of each idiom and subtype.
    std::map<std::pair<uint16_t, uint16_t>, std::map<uint16_t, uint32_t>>
        sizes;

    // In the order of the set, which decides what the messages name first.
    for (const CatalogEntry &entry : set.entries) {
      const auto used = byEntry.find(&entry);
      if (used == byEntry.end())
        continue;

      image::PngImage png;
      image::ColorProfile profile;
      image::ColorOutput output;
      if (!decodeSetPng(context, set, entry, files.at(entry.filename),
                        describe(entry), png, profile)) {
        bad.insert(&entry);
        continue;
      }

      if (wanted.count(&entry) &&
          !addSource(entry, png, profile, sources)) {
        bad.insert(&entry);
        continue;
      }

      // The copies of a Display P3 entry, and all on Catalyst, are in sRGB.
      std::map<bool, image::CarBitmap> bitmaps;
      for (const Slot *slot : used->second) {
        const bool srgb =
            slot->copy || context.profile == image::CAR_CATALYST;
        auto found = bitmaps.find(srgb);
        if (found == bitmaps.end()) {
          image::Bitmap copy = png.bitmap;
          if (!convertSetColors(context, set, describe(entry), png.depth,
                                profile,
                                srgb ? image::TARGET_SRGB
                                     : image::TARGET_KEEP_P3,
                                copy, output))
            break;

          image::CarBitmap bitmap;
          bitmap.fileName = getRenditionName(entry.filename);
          bitmap.width = png.width;
          bitmap.height = png.height;
          bitmap.format = output == image::OUTPUT_DISPLAY_P3
                              ? image::CAR_BGRA8_P3
                              : image::CAR_BGRA8;
          bitmap.pixels = image::toPremultipliedBgra(copy);
          bitmap.intent = image::CAR_ORIGINAL;
          bitmap.compression = image::CAR_GZIP;
          found = bitmaps.insert(std::make_pair(srgb, std::move(bitmap))).first;
        }

        image::CarKey key;
        key[image::CAR_SCALE] = static_cast<uint16_t>(slot->scale);
        key[image::CAR_DIMENSION2] = getIndex(slot->points);
        if (slot->idiom)
          key[image::CAR_IDIOM] = slot->idiom;
        if (slot->subtype)
          key[image::CAR_SUBTYPE] = slot->subtype;
        if (slot->appearance)
          key[image::CAR_APPEARANCE] = static_cast<uint16_t>(slot->appearance);
        if (slot->wide)
          key[image::CAR_GAMUT] = 1;

        std::string error;
        if (!writer.addIcon(set.name, key, found->second, error)) {
          context.fail(set, error);
          continue;
        }
        ++renditions;
        sizes[std::make_pair(slot->idiom, slot->subtype)]
             [key[image::CAR_DIMENSION2]] =
                 static_cast<uint32_t>(slot->points);
      }
    }

    for (const auto &group : sizes) {
      image::CarKey key;
      if (group.first.first)
        key[image::CAR_IDIOM] = group.first.first;
      if (group.first.second)
        key[image::CAR_SUBTYPE] = group.first.second;

      std::vector<image::CarIconSize> list;
      for (const auto &size : group.second)
        list.push_back({size.second, size.second, size.first});

      std::string error;
      if (writer.addIconSizes(set.name, key, list, error))
        ++renditions;
      else
        context.fail(set, error);
    }
    return renditions;
  }

  // What is said about a set as a whole.
  void report() {
    if (macIgnored)
      warn(describeSet() + " has icons for the Mac, which are not used for "
                           "Mac Catalyst.",
           "Unsupported Configuration");
    if (appearanceIgnored)
      warn(describeSet() + " has dark or tinted icons, which are not used "
                           "for Mac Catalyst.",
           "Unsupported Configuration");
    if (unassigned)
      warn(describeSet() + " has " +
               (unassigned == 1 ? std::string("an unassigned child.")
                                : std::to_string(unassigned) +
                                      " unassigned children."),
           "Ambiguous Content");
  }

  // The plain icon that a file of 'points' and 'scale' is made from: of the
  // images of that scale the smallest that is large enough, else the largest,
  // and without one of that scale the same of the others.
  const Slot *findSource(double points, unsigned scale) const {
    const Slot *best = nullptr;
    const auto isBetter = [&](const Slot &slot) {
      if (!best)
        return true;
      if ((slot.scale == scale) != (best->scale == scale))
        return slot.scale == scale;
      if ((slot.points >= points) != (best->points >= points))
        return slot.points >= points;
      return slot.points >= points ? slot.points < best->points
                                   : slot.points > best->points;
    };
    for (const Slot &slot : slots)
      if (!slot.appearance && !slot.subtype && givesFiles(slot) &&
          isBetter(slot))
        best = &slot;
    return best;
  }

  // The plain icon of an iOS app for one place of the home screen: the image
  // of that size, or the single one, scaled.
  const Slot *findHomeScreen(uint16_t idiom, double points) const {
    const Slot *single = nullptr;
    for (const Slot &slot : slots) {
      if (slot.appearance || slot.subtype || !givesFiles(slot))
        continue;
      if (slot.single)
        single = &slot;
      else if (slot.idiom == idiom && slot.points == points && slot.scale == 2)
        return &slot;
    }
    return single;
  }

  std::vector<Derived> getDerived() const {
    std::vector<Derived> files;
    const auto add = [&](const std::string &name, double points,
                         unsigned scale, const Slot *source) {
      if (source)
        files.push_back({name, points, scale, source});
    };

    if (context.profile != image::CAR_IOS) {
      // The types of actool, in its order. From 10.13 on it writes fewer.
      struct Type {
        const char *type;
        unsigned points, scale;
      };
      static const Type Old[] = {
          {"ic12", 32, 2},  {"ic07", 128, 1}, {"ic13", 128, 2},
          {"ic08", 256, 1}, {"ic04", 16, 1},  {"ic14", 256, 2},
          {"ic09", 512, 1}, {"ic05", 32, 1},  {"ic10", 512, 2},
          {"ic11", 16, 2}};
      static const Type New[] = {{"ic13", 128, 2},
                                 {"ic11", 16, 2},
                                 {"ic04", 16, 1},
                                 {"ic07", 128, 1}};
      const bool old = context.isMac() && context.options.targetMajor == 10 &&
                       context.options.targetMinor < 13;
      const auto addType = [&](const char *type, double points,
                               unsigned scale) {
        add(type, points, scale, findSource(points, scale));
      };
      if (old)
        for (const auto &type : Old)
          addType(type.type, type.points, type.scale);
      else
        for (const auto &type : New)
          addType(type.type, type.points, type.scale);
      return files;
    }

    // The single size is filtered by the devices, but not the files that are
    // made from it.
    const std::string &name = context.options.appIcon;
    add(name + "60x60@2x.png", 60, 2, findHomeScreen(PhoneIdiom, 60));
    // actool leaves "~ipad" out if the entry names a gamut.
    const Slot *pad = findHomeScreen(PadIdiom, 76);
    const bool plain =
        pad && !pad->single && !pad->entry->displayGamut.empty();
    add(name + (plain ? "76x76@2x.png" : "76x76@2x~ipad.png"), 76, 2, pad);
    return files;
  }

  // The pixels of a derived file.
  bool makePixels(const Derived &file, const image::Bitmap &source,
                  image::Bitmap &out) {
    const uint32_t pixels =
        static_cast<uint32_t>(file.points * file.scale + 0.5);
    if (source.width == pixels) {
      out = source;
      return true;
    }
    image::Bitmap scaled;
    std::string error;
    if (!image::scaleImage(source, pixels, pixels, scaled, error)) {
      context.fail(set, describe(*file.source->entry) + ": " + error + ".");
      return false;
    }
    out = image::toPremultipliedRoundTrip(scaled);
    return true;
  }

  bool makePng(const image::Bitmap &bitmap, util::Bytes &png) {
    std::string error;
    if (image::encodePng(bitmap, image::PNG_ENCODE_SRGB, png, error))
      return true;
    context.fail(set, error);
    return false;
  }

  // The .icns file or the PNG files.
  void addFiles(const std::vector<Derived> &derived,
                const Files &files,
                const std::map<const CatalogEntry *, image::Bitmap> &sources,
                std::vector<LooseFile> &loose) {
    std::vector<resources::IcnsElement> elements;
    const CatalogEntry *first = nullptr;

    for (const Derived &file : derived) {
      const auto source = sources.find(file.source->entry);
      if (source == sources.end())
        continue; // its file could not be read
      // actool copies a file of the right size as an icon of an iOS app.
      const bool copied =
          context.profile == image::CAR_IOS &&
          source->second.width ==
              static_cast<uint32_t>(file.points * file.scale + 0.5);
      image::Bitmap bitmap;
      if (!copied && !makePixels(file, source->second, bitmap))
        continue;

      util::Bytes data;
      if (copied) {
        data = files.at(file.source->entry->filename);
        addLooseFile(context, set, *file.source->entry, file.name, data,
                     loose);
      } else if (file.name == "ic04" || file.name == "ic05") {
        elements.push_back(
            {file.name, resources::encodeIcnsArgb(bitmap.samples8)});
      } else if (!makePng(bitmap, data)) {
        continue;
      } else if (context.profile == image::CAR_IOS) {
        addLooseFile(context, set, *file.source->entry, file.name, data,
                     loose);
      } else {
        elements.push_back({file.name, util::toString(data)});
      }
      if (!first)
        first = file.source->entry;
    }

    if (!elements.empty()) {
      util::Bytes data = util::toBytes(resources::writeIcns(elements));
      addLooseFile(context, set, *first, context.options.appIcon + ".icns",
                   data, loose);
    }
  }
};

bool hasFile(const std::vector<LooseFile> &loose, const std::string &name) {
  for (const LooseFile &file : loose)
    if (file.name == name)
      return true;
  return false;
}

plist::Value makeIcons(const std::vector<std::string> &files,
                       const std::string &name) {
  plist::Value primary = plist::makeDict();
  if (!files.empty()) {
    plist::Value list = plist::makeArray();
    for (const std::string &file : files)
      list.append(plist::makeString(file));
    primary.set("CFBundleIconFiles", list);
  }
  if (!name.empty())
    primary.set("CFBundleIconName", plist::makeString(name));
  plist::Value icons = plist::makeDict();
  icons.set("CFBundlePrimaryIcon", primary);
  return icons;
}

// The keys that actool writes for the app icon of an iOS app.
void setMobileKeys(const Context &context, const Icon &icon,
                   const std::vector<LooseFile> &loose,
                   plist::Value &partialPlist) {
  const std::string &name = context.options.appIcon;
  const std::string phone = name + "60x60", pad = name + "76x76";
  const bool hasPhone = hasFile(loose, phone + "@2x.png");
  std::vector<std::string> phoneFiles, padFiles;
  if (hasPhone)
    phoneFiles.push_back(phone);
  if (hasFile(loose, pad + "@2x~ipad.png") ||
      hasFile(loose, pad + "@2x.png")) {
    padFiles = phoneFiles;
    padFiles.push_back(pad);
  }

  // With the single size, the name for phones only if they are targeted.
  bool single = false;
  for (const Slot &slot : icon.slots)
    single = single || slot.single;
  const bool named = !single || context.hasDevice("iphone");

  partialPlist.set("CFBundleIcons",
                   makeIcons(phoneFiles, named ? name : std::string()));
  partialPlist.set("CFBundleIcons~ipad", makeIcons(padFiles, name));
}

// The warnings of actool for the icons that an iOS app has to have.
void checkRequired(Context &context, Icon &icon) {
  const auto has = [&](uint16_t idiom, double points, unsigned scale) {
    for (const Slot &slot : icon.slots)
      // An image of all sizes counts only if it is not for Display P3.
      if (!slot.appearance &&
          (slot.single ? idiom != MarketingIdiom && !slot.wide && !slot.copy
                       : slot.idiom == idiom && slot.points == points &&
                             slot.scale == scale))
        return true;
    return false;
  };
  bool marketing = false;
  for (const Slot &slot : icon.slots)
    marketing = marketing ||
                (!slot.appearance &&
                 ((slot.single && !slot.wide && !slot.copy) ||
                  slot.idiom == MarketingIdiom));

  if (!marketing)
    icon.warn("A 1024x1024 app store icon is required for iOS apps",
              "Missing Content");
  if (context.hasDevice("iphone") && !has(PhoneIdiom, 60, 2))
    icon.warn("A 60x60@2x app icon is required for iPhone apps targeting iOS "
              "7.0 and later",
              "Missing Content");
  if (!context.hasDevice("ipad"))
    return;
  if (!has(PadIdiom, 76, 2))
    icon.warn("A 76x76@2x app icon is required for iPad apps targeting iOS "
              "7.0 and later",
              "Missing Content");
  if (!has(PadIdiom, 83.5, 2))
    icon.warn("A 83.5x83.5@2x app icon is required for iPad apps targeting "
              "iOS 9.0 and later",
              "Missing Content");
}

} // unnamed namespace

std::vector<std::string> getAppIconFileNames(const Context &context,
                                             const std::string &name) {
  if (name.empty() || name.find('/') != std::string::npos)
    return {};
  if (context.profile != image::CAR_IOS)
    return {name + ".icns"};
  return {name + "60x60@2x.png", name + "76x76@2x~ipad.png",
          name + "76x76@2x.png"};
}

size_t addAppIcon(Context &context, image::CarWriter &writer,
                  const CatalogSet &set, const std::vector<size_t> &omitted,
                  unsigned unassignedFiles, std::vector<LooseFile> &loose,
                  plist::Value &partialPlist, bool alternate) {
  Icon icon(context, writer, set);
  if (set.name.find('/') != std::string::npos) {
    icon.unsupported("a namespace, which names of app icons cannot have here");
    return 0;
  }
  if (context.profile == image::CAR_CATALYST && !context.hasDevice("ipad")) {
    icon.unsupported("to be compiled for the Mac idiom of Mac Catalyst, which "
                     "is not supported");
    return 0;
  }

  icon.unassigned = unassignedFiles;
  icon.classify(omitted);
  // actool says nothing about a set with places for the platform and no files.
  const bool empty = icon.slots.empty() && icon.hasEmptyPlace;
  Icon::Files files;
  icon.readFiles(files);
  icon.report();
  if (empty)
    return 0;

  // What is not supported is reported by now.
  if (icon.slots.empty() && icon.leftOut)
    return 0;

  // actool neither warns about what an alternate icon lacks nor says that it
  // has nothing for the platform.
  if (alternate) {
    std::map<const CatalogEntry *, image::Bitmap> unused;
    return icon.addRenditions(files, {}, unused);
  }

  if (icon.slots.empty()) {
    const std::string text = "The stickers icon set, app icon set, or icon "
                             "stack named \"" +
                             util::escape(set.name) +
                             "\" did not have any applicable content.";
    if (context.isMac())
      icon.warn(text, "Missing Content");
    else
      context.fail(set, text);
    return 0;
  }

  std::set<const CatalogEntry *> wanted;
  for (const Derived &file : icon.getDerived())
    wanted.insert(file.source->entry);

  std::map<const CatalogEntry *, image::Bitmap> sources;
  const size_t renditions = icon.addRenditions(files, wanted, sources);
  const std::vector<Derived> derived = icon.dropBad(files, sources);
  if (icon.slots.empty()) {
    if (context.profile == image::CAR_IOS)
      checkRequired(context, icon);
    return renditions;
  }
  if (context.profile != image::CAR_IOS || context.options.standaloneIcons)
    icon.addFiles(derived, files, sources, loose);

  if (context.profile == image::CAR_IOS) {
    checkRequired(context, icon);
    setMobileKeys(context, icon, loose, partialPlist);
  } else if (hasFile(loose, context.options.appIcon + ".icns")) {
    partialPlist.set("CFBundleIconFile",
                     plist::makeString(context.options.appIcon));
    partialPlist.set("CFBundleIconName",
                     plist::makeString(context.options.appIcon));
  }
  return renditions;
}

void addAlternateIconKeys(const std::vector<std::string> &names,
                          plist::Value &partialPlist) {
  plist::Value alternates = plist::makeDict();
  for (const std::string &name : names) {
    plist::Value icon = plist::makeDict();
    icon.set("CFBundleIconName", plist::makeString(name));
    alternates.set(name, icon);
  }

  for (const char *key : {"CFBundleIcons", "CFBundleIcons~ipad"}) {
    plist::Value icons = partialPlist[key];
    if (!icons.isDict())
      icons = plist::makeDict();
    icons.set("CFBundleAlternateIcons", alternates);
    partialPlist.set(key, icons);
  }
}

size_t addIconFolder(Context &context, image::CarWriter &writer,
                     const CatalogSet &set, const std::vector<size_t> &omitted,
                     unsigned unassignedFiles) {
  Icon icon(context, writer, set);
  if (!context.isMac()) {
    context.unsupported(set, icon.describeSet() + " is a .iconset folder, "
                             "which is compiled for macOS only.");
    return 0;
  }

  icon.unassigned = unassignedFiles;
  icon.classify(omitted);
  // actool says nothing about a set with places for the platform and no files.
  const bool empty = icon.slots.empty() && icon.hasEmptyPlace;
  Icon::Files files;
  icon.readFiles(files);
  icon.report();
  if (empty)
    return 0;

  std::map<const CatalogEntry *, image::Bitmap> sources;
  return icon.addRenditions(files, {}, sources);
}

} // namespace compile
