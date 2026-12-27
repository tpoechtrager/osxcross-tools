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

#include "compile/colors.h"

#include <cmath>
#include <limits>
#include <locale>
#include <sstream>

#include "common/base/util/text.h"
#include "compile/system-colors.h"

namespace compile {
namespace {

using resources::CatalogNumber;

// The leading number of 'text' in the C locale.
bool readNumber(const std::string &text, double &value) {
  std::istringstream stream(text);
  stream.imbue(std::locale::classic());
  return static_cast<bool>(stream >> value) && std::isfinite(value);
}

// The leading integer: spaces, a sign and digits.
bool readInteger(const std::string &text, double &value) {
  size_t i = text.find_first_not_of(" \t");
  if (i == std::string::npos)
    return false;
  const bool negative = text[i] == '-';
  if (negative || text[i] == '+')
    ++i;

  const size_t first = i;
  value = 0;
  for (; i < text.size() && text[i] >= '0' && text[i] <= '9'; ++i)
    value = value * 10 + (text[i] - '0');

  if (negative)
    value = -value;
  return i > first && std::isfinite(value);
}

// A decimal is stored with the precision of a float.
double toFloat(double value) {
  if (std::fabs(value) > std::numeric_limits<float>::max())
    return value;
  return static_cast<float>(value);
}

// How actool reads a component. 'odd' is set for a text that is read in part
// only.
bool readComponent(const CatalogNumber &number, double &value, bool &odd) {
  const std::string &text = number.text;

  switch (number.form) {
  case resources::NUMBER_JSON:
    return readNumber(text, value);
  case resources::NUMBER_HEX: {
    double full = 1;
    value = 0;
    for (size_t i = 2; i < text.size(); ++i) {
      const char c = text[i];
      value = value * 16 +
              (c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
      full *= 16;
    }
    value /= full - 1;
    return true;
  }
  case resources::NUMBER_INTEGER:
    if (!readInteger(text, value))
      return false;
    value /= 255;
    return true;
  case resources::NUMBER_DECIMAL:
    if (!readNumber(text, value))
      return false;
    value = toFloat(value);
    return true;
  case resources::NUMBER_ABSENT:
    break;
  }

  // A missing component is 0.
  if (text.empty()) {
    value = 0;
    return true;
  }

  odd = true;
  if (text.find('.') != std::string::npos) {
    if (!readNumber(text, value))
      return false;
    value = toFloat(value);
    return true;
  }
  if (!readInteger(text, value))
    return false;
  value /= 255;
  return true;
}

// Names that iOS and macOS share; actool does not warn about them on another
// platform.
bool isShared(const std::string &name) {
  static const char *const Names[] = {
      "label",        "secondaryLabel", "tertiaryLabel", "quaternaryLabel",
      "systemBlue",   "systemBrown",    "systemCyan",    "systemGray",
      "systemGreen",  "systemIndigo",   "systemMint",    "systemOrange",
      "systemPink",   "systemPurple",   "systemRed",     "systemTeal",
      "systemYellow"};

  for (const char *shared : Names)
    if (name == std::string(shared) + "Color")
      return true;
  return false;
}

// actool takes every other value as Display P3.
image::CarColorSpace getColorSpace(const std::string &name) {
  static const struct {
    const char *name;
    image::CarColorSpace space;
  } Spaces[] = {{"srgb", image::CAR_SRGB},
                {"gray-gamma-22", image::CAR_GRAY},
                {"extended-srgb", image::CAR_EXTENDED_SRGB},
                {"extended-linear-srgb", image::CAR_EXTENDED_LINEAR_SRGB},
                {"extended-gray", image::CAR_EXTENDED_GRAY}};

  for (const auto &space : Spaces)
    if (name == space.name)
      return space.space;
  return image::CAR_DISPLAY_P3;
}

const char *getPlatformName(const std::string &platform) {
  return platform == "ios"       ? "iOS"
         : platform == "osx"     ? "macOS"
         : platform == "watchos" ? "watchOS"
                                 : "Universal";
}

void makeSystemColor(Context &context, const resources::CatalogSet &set,
                     const resources::CatalogColor &source,
                     image::CarColor &color) {
  const bool mac = context.isMac();
  const std::string own = mac ? "osx" : "ios";
  const std::string platform =
      source.platform.empty() ? "universal" : source.platform;
  // The names of the platform that is built come first, then those of the
  // platform of the reference.
  const SystemColorValue *value = findSystemColor(source.reference, mac, mac);
  if (!value && (platform == "ios" || platform == "osx"))
    value = findSystemColor(source.reference, mac, platform == "osx");
  const std::string name = util::escape(source.reference);

  if (platform != own && !isShared(source.reference))
    context.warn(set,
                 util::escape(set.name) +
                     " references a system color named " + name +
                     " for platform " + getPlatformName(platform) +
                     ", but the catalog is building for " +
                     (mac ? "macOS" : "iOS") +
                     ". The color may appear differently at runtime.",
                 "Unsupported Configuration");

  if (!value) {
    context.warn(set,
                 std::string("Unable to find ") + getPlatformName(platform) +
                     " system color named: " + name +
                     ", older systems will not see the expected value",
                 "Unsupported Configuration");
    color.space = image::CAR_SRGB;
    color.components = {0.567, 0.464, 1, 1};
  } else {
    const bool gray = value->space == image::CAR_GRAY ||
                      value->space == image::CAR_EXTENDED_GRAY;
    color.space = value->space;
    color.components.assign(value->components,
                            value->components + (gray ? 2 : 4));
  }
  color.systemName = source.reference;
}

} // unnamed namespace

bool makeColor(Context &context, const resources::CatalogSet &set,
               const resources::CatalogEntry &entry, image::CarColor &color) {
  const resources::CatalogColor &source = entry.color;
  color = image::CarColor();
  const std::string where = "The color set \"" + util::escape(set.name) + "\"";

  if (!source.reference.empty()) {
    if (source.reference.size() > 255 ||
        !util::isUTF8(source.reference) ||
        source.reference.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
            "0123456789_") != std::string::npos) {
      context.unsupported(set, where + " has the unusual system color name \"" +
                                   util::escape(source.reference) + "\".");
      return false;
    }
    makeSystemColor(context, set, source, color);
    return true;
  }

  const std::string &space = source.colorSpace;
  color.space = getColorSpace(space);

  if (space == "extended-linear-gray") {
    context.unsupported(set, where + " has the color space \"" + space +
                                 "\", which is not supported.");
    return false;
  }
  if (color.space == image::CAR_DISPLAY_P3 && !space.empty() &&
      space != "display-p3")
    context.warn(set,
                 where + " has the color space \"" + util::escape(space) +
                     "\", which is stored as Display P3, as actool does.",
                 "Unsupported Configuration");

  std::vector<const CatalogNumber *> numbers;
  if (color.space == image::CAR_GRAY || color.space == image::CAR_EXTENDED_GRAY)
    numbers = {&source.white, &source.alpha};
  else
    numbers = {&source.red, &source.green, &source.blue, &source.alpha};

  for (const CatalogNumber *number : numbers) {
    double value = 0;
    bool odd = false;
    if (!readComponent(*number, value, odd)) {
      context.unsupported(set, where + " has the component \"" +
                                   util::escape(number->text) +
                                   "\", which is not a number.");
      return false;
    }
    if (odd)
      context.warn(set,
                   where + " has the component \"" +
                       util::escape(number->text) +
                       "\", which is read in part only, as actool does.",
                   "Unsupported Configuration");
    color.components.push_back(value);
  }

  double &alpha = color.components.back();
  if (!(alpha >= 0 && alpha <= 1)) {
    context.warn(set, where + " has an alpha outside of 0 to 1, which is cut.",
                 "Unsupported Configuration");
    alpha = alpha > 1 ? 1 : 0;
  }
  return true;
}

} // namespace compile
