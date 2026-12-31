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

#include "uikit/colors.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "document/reader.h"
#include "document/resources.h"
#include "uikit/color-math.h"

namespace uikit {

namespace {

// A color as the NIB stores it.
struct Components {
  Components() : gray(false), value(), alpha(1) {}

  bool gray;
  double value[3];
  double alpha;
};

double roundToDigits(double value) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.9e", value);
  return std::strtod(text, nullptr);
}

// A component between 0 and 1. The numbers of a view of a storyboard count to
// ten digits, those of a XIB and of the resources in full.
bool readComponent(document::Reader &reader, const char *attribute,
                   bool full, double &value) {
  value = reader.number(attribute, -1);
  if (!reader.has(attribute) || !(value >= 0 && value <= 1)) {
    reader.refuse(attribute);
    return false;
  }
  if (!full)
    value = roundToDigits(value);
  value += 0.0; // -0.0 is written as 0.0
  return true;
}

// Apple's ibtool takes a gray that is within FLT_EPSILON of black or white
// for that color; where exactly it does is not measured.
bool isAlmost(double value, double limit) {
  return value != limit && std::fabs(value - limit) < 1e-6;
}

bool checkGray(document::Reader &reader, const Components &color) {
  const double white = color.value[0];
  if (isAlmost(white, 0) || isAlmost(white, 1)) {
    reader.refuse("white");
    return false;
  }
  if ((white == 0 || white == 1) &&
      (isAlmost(color.alpha, 0) || isAlmost(color.alpha, 1))) {
    reader.refuse("alpha");
    return false;
  }
  return true;
}

bool readRgb(document::Reader &reader, bool full, Components &color) {
  return readComponent(reader, "red", full, color.value[0]) &&
         readComponent(reader, "green", full, color.value[1]) &&
         readComponent(reader, "blue", full, color.value[2]) &&
         readComponent(reader, "alpha", full, color.alpha);
}

bool readWhite(document::Reader &reader, bool full, Components &color) {
  color.gray = true;
  return readComponent(reader, "white", full, color.value[0]) &&
         readComponent(reader, "alpha", full, color.alpha);
}

// A color of a view that has its numbers.
bool readValues(document::Reader &reader, const document::Head &head,
                Components &color) {
  const bool matched = head.colorMatched;
  const bool full = !head.storyboard;
  const std::string space = reader.text("colorSpace", "");
  const std::string custom =
      space == "custom" ? reader.text("customColorSpace", "") : std::string();
  const bool calibrated = space == "calibratedWhite";

  if (!matched) {
    // A document from before Xcode 8. Only black is measured.
    if (!calibrated || !readWhite(reader, full, color) ||
        color.value[0] != 0 || color.alpha != 1) {
      reader.refuseElement("of a document that is not colorMatched is only "
                           "supported in calibrated black");
      return false;
    }
    color.gray = false;
    color.value[1] = color.value[2] = 0;
    return true;
  }
  if (custom == "sRGB")
    return readRgb(reader, full, color);
  if (custom == "displayP3") {
    if (!readRgb(reader, full, color))
      return false;
    const float p3[3] = {static_cast<float>(color.value[0]),
                         static_cast<float>(color.value[1]),
                         static_cast<float>(color.value[2])};
    float srgb[3];
    convertP3(p3, srgb);
    for (int i = 0; i < 3; ++i)
      color.value[i] = srgb[i];
    return true;
  }
  if (custom == "genericGamma22GrayColorSpace")
    return readWhite(reader, full, color) &&
           checkGray(reader, color);
  if (calibrated) {
    if (!readWhite(reader, full, color))
      return false;
    // White that is not opaque is converted like the other grays and comes
    // out too close to white, and black that is not was only measured in XIBs.
    if (color.alpha != 1 &&
        (color.value[0] == 1 || (color.value[0] == 0 && !full))) {
      reader.refuse("alpha");
      return false;
    }
    // Black and white stay exact.
    if (color.value[0] != 0 && color.value[0] != 1)
      color.value[0] =
          convertCalibratedWhite(static_cast<float>(color.value[0]));
    return checkGray(reader, color);
  }
  reader.refuse("colorSpace");
  return false;
}

std::string formatShort(double value) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.3g", value);
  return text;
}

void setComponent(resources::Object &object, const std::string &key,
                  double value) {
  object.setNumber(key, static_cast<float>(value));
  if (static_cast<double>(static_cast<float>(value)) != value)
    object.setNumber(key + "-Double", value);
}

void setColor(resources::Object &object, const Components &color) {
  object.setInteger("UIColorComponentCount", color.gray ? 2 : 4);
  std::string text;
  if (color.gray) {
    setComponent(object, "UIWhite", color.value[0]);
    text = formatShort(color.value[0]);
  } else {
    const char *const keys[3] = {"UIRed", "UIGreen", "UIBlue"};
    for (int i = 0; i < 3; ++i) {
      setComponent(object, keys[i], color.value[i]);
      text += (i ? " " : "") + formatShort(color.value[i]);
    }
  }
  setComponent(object, "UIAlpha", color.alpha);
  if (color.alpha != 1)
    text += " " + formatShort(color.alpha);
  object.setData(color.gray ? "NSWhite" : "NSRGB", util::toBytes(text));
  object.setInteger("NSColorSpace", color.gray ? 4 : 2);
}

// The names that UIKit has for some grays.
const char *getGrayName(const Components &color) {
  if (!color.gray)
    return nullptr;
  if (color.alpha == 1 && color.value[0] == 0)
    return "blackColor";
  if (color.alpha == 1 && color.value[0] == 1)
    return "whiteColor";
  if (color.alpha == 0 && color.value[0] == 0)
    return "clearColor";
  return nullptr;
}

// The <color> of a resource, or null.
const document::Node *readResourceColor(const nib::Pass &pass,
                                        const document::Node &resource) {
  document::Reader reader(resource, pass.problems);
  const document::Node *color = reader.child("color", "");
  if (!color)
    reader.refuseElement("without a color is not supported");
  return color;
}

// The values of a system color come from a table of ibtool, not from the
// document.
bool readSystemColor(const nib::Pass &pass, document::Reader &reader,
                     Components &color) {
  if (reader.text("systemColor", "") != "systemBackgroundColor") {
    reader.refuse("systemColor");
    return false;
  }
  const document::Node *resource = document::findResource(
      pass.document, "systemColor", "systemBackgroundColor", pass.problems);
  if (!resource) {
    reader.refuseElement("without its resource is not supported");
    return false;
  }
  if (const document::Node *value = readResourceColor(pass, *resource)) {
    document::Reader entry(*value, pass.problems);
    Components listed;
    if (entry.text("colorSpace", "") != "custom" ||
        entry.text("customColorSpace", "") != "genericGamma22GrayColorSpace" ||
        !readWhite(entry, /*full=*/true, listed) ||
        listed.value[0] != 1 || listed.alpha != 1)
      entry.refuseElement("is not the usual value of the system color");
  }
  color.gray = true;
  color.value[0] = 1;
  return true;
}

bool readNamedColor(const nib::Pass &pass, document::Reader &reader,
                    const std::string &name, Components &color) {
  const document::Node *resource = document::findResource(
      pass.document, "namedColor", name, pass.problems);
  const document::Node *value =
      resource ? readResourceColor(pass, *resource) : nullptr;
  if (!value) {
    reader.refuse("name");
    return false;
  }
  document::Reader entry(*value, pass.problems);
  if (entry.text("colorSpace", "") != "custom" ||
      entry.text("customColorSpace", "") != "sRGB") {
    entry.refuse("colorSpace");
    return false;
  }
  if (!readRgb(entry, true, color))
    return false;
  // Only components with the precision of a float are measured.
  for (const double component :
       {color.value[0], color.value[1], color.value[2], color.alpha}) {
    if (static_cast<double>(static_cast<float>(component)) != component) {
      entry.refuseElement("with more digits than a float has is not "
                          "supported");
      return false;
    }
  }
  return true;
}

// Equal colors of one NIB are one object.
std::string getContent(const Components &color, const std::string &systemName,
                       const std::string &catalogName) {
  char text[128];
  std::snprintf(text, sizeof(text), "color %d %a %a %a %a ", color.gray,
                color.value[0], color.value[1], color.value[2], color.alpha);
  return text + systemName + " " + catalogName;
}

} // unnamed namespace

resources::Object *makeBlackColor(const std::string &name,
                                  nib::Builder &builder) {
  Components black;
  black.gray = true;
  resources::Object *&object = builder.getNamed(getContent(black, name, ""));
  if (!object) {
    resources::Graph &graph = builder.getGraph();
    object = graph.make("UIColor", "UIColor");
    object->setObject("UISystemColorName", graph.text("NSString", name));
    setColor(*object, black);
  }
  return object;
}

resources::Object *makeSecondaryLabelColor(nib::Builder &builder) {
  const char *const name = "secondaryLabelColor";
  Components label;
  label.gray = false;
  label.value[0] = label.value[1] = 0.2352941176;
  label.value[2] = 0.262745098;
  label.alpha = 0.6;
  resources::Object *&object = builder.getNamed(getContent(label, name, ""));
  if (!object) {
    resources::Graph &graph = builder.getGraph();
    object = graph.make("UIColor", "UIColor");
    object->setObject("UISystemColorName", graph.text("NSString", name));
    setColor(*object, label);
  }
  return object;
}

Color makeColor(const document::Node &node, nib::Builder &builder) {
  const nib::Pass &pass = builder.getPass();
  resources::Graph &graph = builder.getGraph();
  document::Reader reader(node, pass.problems);
  Color result;
  result.kind = reader.has("name")          ? Color::NAMED
                : reader.has("systemColor") ? Color::SYSTEM
                                            : Color::VALUES;
  const std::string name = reader.text("name", "");

  Components components;
  bool ok;
  if (result.kind == Color::NAMED) {
    // Without colorMatched, Apple's ibtool converts the components.
    if (name.empty() || !pass.head.colorMatched) {
      reader.refuse("name");
      return result;
    }
    ok = readNamedColor(pass, reader, name, components);
  } else if (result.kind == Color::SYSTEM) {
    ok = readSystemColor(pass, reader, components);
  } else {
    ok = readValues(reader, pass.head, components);
  }
  if (!ok)
    return result;

  const char *grayName = result.kind == Color::VALUES
                             ? getGrayName(components)
                             : nullptr;
  const std::string systemName =
      result.kind == Color::SYSTEM ? "systemBackgroundColor"
                                   : (grayName ? grayName : "");

  resources::Object *&object =
      builder.getNamed(getContent(components, systemName, name));
  if (!object) {
    object = graph.make("UIColor", "UIColor");
    if (!systemName.empty())
      object->setObject("UISystemColorName",
                        graph.text("NSString", systemName));
    if (result.kind == Color::NAMED) {
      object->setObject("UIDynamicCatalogName", graph.text("NSString", name));
      object->setBoolean("UIDynamicCatalogUseNibBundle", true);
    }
    setColor(*object, components);
  }
  result.object = object;
  return result;
}

resources::Object *makeForegroundColor(const document::Node &node,
                                       nib::Builder &builder) {
  const Color color = makeColor(node, builder);
  if (color.object && color.kind == Color::NAMED &&
      builder.getPass().target.runtime < target::Version(13, 0))
    builder.getPass().problems.add(node, "A named color in this place is not "
                                         "supported before iOS 13.0.");
  return color.object;
}

} // namespace uikit
