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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// The colors of the catalog "System", which have a plain color beside them for
// systems without the name, and the colors with components.

#include "appkit/colors.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <vector>

namespace appkit {

namespace {

// The components that Apple's ibtool wrote, on macOS 27.3 in the four runs of
// the reference. NSWhite and NSRGB end in a NUL byte, NSComponents do not.
struct Components {
  std::string plain;      // NSWhite or NSRGB
  std::string components; // NSComponents
  bool gray;
};

const Components Black = {"0", "0 1", true};
const Components White = {"1", "1 1", true};
const Components LightGray = {"0.602715373", "0.6666666667 1", true};
const Components DarkGray = {"0.2637968361", "0.3333333333 1", true};
const Components MiddleGray = {"0.4246723652", "0.5 1", true};
const Components Blue = {"0 0 0.9981992245", "0 0 1 1", false};
const Components Red = {"0.9859541655 0 0.02694000863", "1 0 0 1", false};

const struct {
  const char *name;
  const Components &components;
} SystemColors[] = {
    {"textColor", Black},
    {"controlTextColor", Black},
    {"labelColor", Black},
    {"headerTextColor", Black},
    {"selectedTextColor", Black},
    {"textBackgroundColor", White},
    {"headerColor", White},
    {"windowFrameTextColor", White},
    {"controlColor", LightGray},
    {"controlBackgroundColor", LightGray},
    {"selectedTextBackgroundColor", LightGray},
    {"underPageBackgroundColor", LightGray},
    {"controlShadowColor", DarkGray},
    {"disabledControlTextColor", DarkGray},
    {"secondaryLabelColor", DarkGray},
    {"gridColor", MiddleGray},
    {"tertiaryLabelColor", MiddleGray},
    {"windowBackgroundColor", MiddleGray},
    {"linkColor", Blue},
    {"systemBlueColor", Blue},
    {"controlAccentColor", Blue},
    {"systemRedColor", Red},
};

// These have another color of the catalog beside them instead.
const struct {
  const char *name, *fallback;
} SystemAliases[] = {
    {"separatorColor", "gridColor"},
    {"_sourceListBackgroundColor", "controlBackgroundColor"},
};

util::Bytes toBytes(const std::string &text, bool terminated) {
  util::Bytes bytes(text.begin(), text.end());
  if (terminated)
    bytes.push_back(0);
  return bytes;
}

resources::Object *makeGraySpace(nib::Builder &builder) {
  resources::Object *&space = builder.getNamed("colorspace:gray");
  if (space)
    return space;
  space = builder.getGraph().make("NSColorSpace", "NSColorSpace");
  space->setInteger("NSID", 9);
  space->setInteger("NSModel", 0);
  return space;
}

// One object for all colors with the same components.
resources::Object *getPlainColor(const Components &color,
                                 nib::Builder &builder) {
  resources::Object *&object =
      builder.getNamed(std::string("color:") + color.components);
  if (object)
    return object;
  object = builder.getGraph().make("NSColor", "NSColor");
  object->setInteger("NSColorSpace", color.gray ? 3 : 1);
  object->setData(color.gray ? "NSWhite" : "NSRGB",
                  toBytes(color.plain, true));
  object->setObject("NSCustomColorSpace", color.gray ? makeGraySpace(builder)
                                                     : makeRgbSpace(builder));
  object->setData("NSComponents", toBytes(color.components, false));
  object->setData("NSLinearExposure", toBytes("1", false));
  return object;
}

// A component as Apple's ibtool writes it.
std::string formatComponent(double value) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.10g", value == 0 ? 0.0 : value);
  return text;
}

// Whether Apple's ibtool writes one object for two colors with the same
// components, or one for each. NSColor decides this by the values, and only
// for those below is the answer measured.
enum class Sharing { SHARED, SEPARATE, UNKNOWN };

bool isOneOf(double value, std::initializer_list<double> values) {
  return std::find(values.begin(), values.end(), value) != values.end();
}

// Whether the value is exactly a multiple of 1/scale.
bool isExactMultiple(double value, double scale) {
  return std::nearbyint(value * scale) / scale == value;
}

// One of the 256 values of a byte, to every digit of a double.
bool isByte(double value) { return isExactMultiple(value, 255); }

// Of values with more than three decimals.
Sharing getLongSharing(const std::vector<double> &components, double alpha) {
  if (std::all_of(components.begin(), components.end(), isByte)) {
    if (alpha == 0 || alpha == 1 || alpha == 128.0 / 255)
      return Sharing::SHARED;
    if (alpha == 0.5)
      return Sharing::SEPARATE;
  }
  // Shorter binary fractions and 16 bit values are shared in some cases.
  std::vector<double> all = components;
  all.push_back(alpha);
  for (const double one : all)
    if (!isExactMultiple(one, 1000) &&
        (isExactMultiple(one, 4096) || isExactMultiple(one, 65535)))
      return Sharing::UNKNOWN;
  return Sharing::SEPARATE;
}

Sharing getSharing(const std::vector<double> &components, double alpha) {
  std::vector<double> all = components;
  all.push_back(alpha);
  if (!std::all_of(all.begin(), all.end(),
                   [](double one) { return isExactMultiple(one, 1000); }))
    return getLongSharing(components, alpha);
  if (components.size() == 1)
    return std::all_of(all.begin(), all.end(),
                       [](double one) {
                         return isExactMultiple(one, 100) || one == 0.125;
                       })
               ? Sharing::SHARED
               : Sharing::UNKNOWN;

  const double value = components[0];
  const bool halfOrNone = alpha == 0 || alpha == 0.5;
  const bool gray = value == components[1] && value == components[2];
  const bool binary =
      std::all_of(components.begin(), components.end(),
                  [](double one) { return one == 0 || one == 1; });
  if (binary && (alpha == 0 || alpha == 1 || (gray && alpha == 0.5)))
    return Sharing::SHARED;
  if (binary && alpha == 0.5)
    return Sharing::SEPARATE;
  if (gray && isOneOf(value, {0.1, 0.2, 0.5})) {
    if (alpha == 1)
      return Sharing::SHARED;
    if (halfOrNone)
      return Sharing::SEPARATE;
  }
  return Sharing::UNKNOWN;
}

// Equal colors, and only those, have the same text.
std::string formatExact(const std::vector<double> &components, double alpha) {
  std::string text;
  std::vector<double> all = components;
  all.push_back(alpha);
  for (const double one : all) {
    char value[32];
    std::snprintf(value, sizeof(value), " %.17g", one == 0 ? 0.0 : one);
    text += value;
  }
  return text;
}

// A component between 0 and 1, which the color needs.
double readComponent(document::Reader &color, const char *name) {
  if (!color.has(name))
    color.refuseElement(std::string("without ") + name + " is not supported");
  const double value = color.number(name, 0);
  // Apple's ibtool cuts others off.
  if (value < 0 || value > 1)
    color.refuse(name);
  return value;
}

// A color of a space without a profile: the components and an alpha other
// than 1. 'custom' is the calibrated gray that the document calls "custom".
resources::Object *makeDeviceColor(document::Reader &color, int64_t space,
                                   bool gray, bool custom,
                                   nib::Builder &builder) {
  std::string text;
  const std::vector<const char *> names =
      gray ? std::vector<const char *>{"white"}
           : std::vector<const char *>{"red", "green", "blue"};
  std::vector<double> components;
  double alpha = 1;
  for (size_t i = 0; i <= names.size(); ++i) {
    const bool last = i == names.size();
    const double value = readComponent(color, last ? "alpha" : names[i]);
    if (!last) {
      text += (i ? " " : "") + formatComponent(value);
      components.push_back(value);
    } else {
      alpha = value;
    }
  }
  if (alpha != 1)
    text += " " + formatComponent(alpha);

  // For a storyboard Apple's ibtool takes colors with the same written values
  // for the same, and decides by those values from macOS 15.0 on. Below, it
  // decides by the values of the document where the written ones would not be
  // shared.
  const std::vector<double> exact = components;
  const double exactAlpha = alpha;
  const bool storyboard = builder.getPass().head.storyboard;
  if (storyboard) {
    for (double &value : components)
      value = std::stod(formatComponent(value));
    alpha = std::stod(formatComponent(alpha));
  }
  Sharing sharing = getSharing(components, alpha);
  if (sharing == Sharing::SEPARATE && builder.isOldStoryboard())
    sharing = getSharing(exact, exactAlpha);
  // A color that is not shared is not one that a later one can be.
  const std::string name = std::to_string(space) + (custom ? "c:" : ":") +
                           formatExact(components, alpha);
  resources::Object *&shared = builder.getNamed("color:" + name);
  resources::Object *&unknown = builder.getNamed("unknown-color:" + name);
  if (shared && sharing == Sharing::SHARED)
    return shared;
  if ((sharing == Sharing::UNKNOWN && (shared || unknown)) ||
      (sharing == Sharing::SHARED && unknown))
    color.refuseElement("that equals another color with these components is "
                        "not supported");
  resources::Graph &graph = builder.getGraph();
  resources::Object *object = graph.make("NSColor", "NSColor");
  object->setInteger("NSColorSpace", space);
  object->setData(gray ? "NSWhite" : "NSRGB", toBytes(text, true));
  if (custom) {
    resources::Object *&generic = builder.getNamed("colorspace:custom-gray");
    if (!generic) {
      generic = graph.make("NSColorSpace", "NSColorSpace");
      generic->setInteger("NSID", 2);
    }
    object->setObject("NSCustomColorSpace", generic);
  }
  if (sharing == Sharing::SHARED)
    shared = object;
  else if (sharing == Sharing::UNKNOWN)
    unknown = object;
  return object;
}

// A color of the space sRGB. Apple's ibtool writes it as a plain color of the
// generic space, with converted components. Only black and white, which the
// conversion keeps, are supported. genericGamma22Gray is converted alike, but
// loads in another space than Apple's NIB, which keeps the profile.
resources::Object *makeConvertedColor(document::Reader &color,
                                      nib::Builder &builder) {
  const char *const names[] = {"red", "green", "blue"};
  const double value = readComponent(color, names[0]);
  for (const char *name : names)
    if (readComponent(color, name) != value || (value != 0 && value != 1))
      color.refuse(name);
  const double alpha = readComponent(color, "alpha");
  if (!isExactMultiple(alpha, 1000))
    color.refuse("alpha");

  std::string plain;
  for (size_t i = 0; i < 3; ++i)
    plain += (i ? " " : "") + formatComponent(value);
  std::string components = plain + " " + formatComponent(alpha);
  if (alpha != 1)
    plain = components;
  return getPlainColor({plain, components, false}, builder);
}

} // unnamed namespace

resources::Object *makeRgbSpace(nib::Builder &builder) {
  resources::Object *&space = builder.getNamed("colorspace:rgb");
  if (space)
    return space;
  space = builder.getGraph().make("NSColorSpace", "NSColorSpace");
  space->setInteger("NSID", 7);
  return space;
}

bool isCalibratedGray(const document::Node &node, double white,
                      nib::Builder &builder) {
  document::Reader color(node, builder.getPass().problems);
  const std::string space = color.text("colorSpace", "");
  return (space == "calibratedWhite" ||
          (space == "custom" &&
           color.text("customColorSpace", "") == "calibratedWhite")) &&
         color.number("white", 0) == white && color.number("alpha", 1) == 1;
}

resources::Object *readColor(document::Reader &reader, const char *key,
                             nib::Builder &builder) {
  const document::Node *node = reader.child("color", key);
  if (!node)
    return nullptr;
  document::Reader color(*node, builder.getPass().problems);
  const std::string space = color.text("colorSpace", "");
  if (space == "catalog") {
    color.expect("catalog", "System");
    const std::string name = color.text("name", "");
    if (name.empty()) {
      color.refuseElement("needs a name");
      return nullptr;
    }
    return makeSystemColor(color, name, builder);
  }
  const struct {
    const char *name;
    int64_t space;
    bool gray;
  } spaces[] = {{"calibratedRGB", 1, false},
                {"deviceRGB", 2, false},
                {"calibratedWhite", 3, true},
                {"deviceWhite", 4, true}};
  for (const auto &entry : spaces)
    if (space == entry.name)
      return makeDeviceColor(color, entry.space, entry.gray, false, builder);
  if (space == "custom") {
    const std::string custom = color.text("customColorSpace", "");
    if (custom == "calibratedWhite")
      return makeDeviceColor(color, 3, true, true, builder);
    if (custom == "sRGB")
      return makeConvertedColor(color, builder);
    color.refuse("customColorSpace");
    return nullptr;
  }
  color.refuse("colorSpace");
  return nullptr;
}

std::string readColorName(document::Reader &reader, const char *key,
                          nib::Builder &builder) {
  const document::Node *node = reader.child("color", key);
  if (!node)
    return std::string();
  document::Reader color(*node, builder.getPass().problems);
  color.expect("colorSpace", "catalog");
  color.expect("catalog", "System");
  const std::string name = color.text("name", "");
  if (name.empty())
    color.refuseElement("needs a name");
  return name;
}

resources::Object *makeSystemColor(document::Reader &reader,
                                   const std::string &name,
                                   nib::Builder &builder) {
  resources::Object *&object = builder.getNamed("systemcolor:" + name);
  if (object)
    return object;
  resources::Graph &graph = builder.getGraph();
  const auto make = [&](resources::Object *plain) {
    object = graph.make("NSColor", "NSColor");
    object->setInteger("NSColorSpace", 6);
    object->setObject("NSCatalogName", graph.text("NSString", "System"));
    object->setObject("NSColorName", graph.text("NSString", name));
    object->setObject("NSColor", plain);
    return object;
  };
  for (const auto &alias : SystemAliases)
    if (name == alias.name)
      return make(makeSystemColor(reader, alias.fallback, builder));
  for (const auto &color : SystemColors) {
    if (name != color.name)
      continue;
    return make(getPlainColor(color.components, builder));
  }
  reader.refuseElement("uses the system color \"" + name +
                       "\", which is not supported");
  return nullptr;
}

} // namespace appkit
