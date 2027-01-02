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
#include <vector>

#include "document/reader.h"
#include "document/resources.h"
#include "uikit/color-math.h"
#include "uikit/controllers.h"
#include "uikit/system-colors.h"

namespace uikit {

namespace {

// A color as the NIB stores it.
struct Components {
  Components() : gray(false), value(), alpha(1) {}

  bool gray;
  double value[3];
  double alpha;
};

Components getComponents(const SystemColor &system) {
  Components color;
  color.gray = system.gray;
  color.value[0] = system.red;
  color.value[1] = system.green;
  color.value[2] = system.blue;
  color.alpha = system.alpha;
  return color;
}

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

// Calibrated and device RGB of a view, which Apple's ibtool converts.
bool readConvertedRgb(document::Reader &reader, bool full,
                      void (*convert)(const float (&)[3], float (&)[3]),
                      Components &color) {
  if (!readRgb(reader, full, color))
    return false;
  const float rgb[3] = {static_cast<float>(color.value[0]),
                        static_cast<float>(color.value[1]),
                        static_cast<float>(color.value[2])};
  float srgb[3];
  convert(rgb, srgb);
  for (int i = 0; i < 3; ++i)
    color.value[i] = srgb[i];
  return true;
}

// A color that has its numbers, of a view or of a named color in the resources.
bool readValues(document::Reader &reader, bool matched, bool full,
                Components &color) {
  const std::string space = reader.text("colorSpace", "");
  const std::string custom =
      space == "custom" ? reader.text("customColorSpace", "") : std::string();
  const bool calibrated = space == "calibratedWhite";

  if (!matched) {
    // Apple's ibtool takes calibrated components as they are, a gray as its
    // RGB. It converts the other spaces in a way that is not known.
    if (calibrated || custom == "calibratedWhite") {
      if (!readWhite(reader, full, color))
        return false;
      // The three are floats, unlike the alpha and the components of RGB,
      // and in a storyboard the float counts to ten digits.
      color.gray = false;
      color.value[0] = static_cast<float>(color.value[0]);
      if (!full)
        color.value[0] = roundToDigits(color.value[0]);
      color.value[1] = color.value[2] = color.value[0];
      return true;
    }
    if (space == "calibratedRGB" || custom == "calibratedRGB")
      return readRgb(reader, full, color);
    reader.refuseElement("of a document that is not colorMatched is only "
                         "supported in calibrated gray or RGB");
    return false;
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
  if (space == "calibratedRGB" || custom == "calibratedRGB")
    return readConvertedRgb(reader, full, convertCalibratedRgb, color);
  // Only in XIBs was this one measured.
  if (full && space == "deviceRGB")
    return readConvertedRgb(reader, full, convertDeviceRgb, color);
  if (calibrated) {
    if (!readWhite(reader, full, color))
      return false;
    // White that is not opaque is converted like the other grays and comes
    // out too close to white.
    if (color.alpha != 1 && color.value[0] == 1) {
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

// Whether two components are the same float, as Apple's ibtool compares them.
bool isSameFloat(double first, double second) {
  return static_cast<float>(first) == static_cast<float>(second);
}

// A grouped table view takes this sRGB color for the system color that had
// these values. A named color and a gray of this lightness stay what they are.
bool isGroupedGray(const Components &color) {
  return !color.gray && isSameFloat(color.value[0], 242 / 255.0) &&
         isSameFloat(color.value[1], 242 / 255.0) &&
         isSameFloat(color.value[2], 247 / 255.0) &&
         isSameFloat(color.alpha, 1);
}

// The background that Apple's ibtool 27.3 writes for this one at 12.0 to 26.0.
// 'name' is the system name of the color, if it has one.
void replaceBackground(Background background, bool storyboard,
                       Components &color, std::string &name) {
  const bool white = name == "whiteColor";
  switch (background) {
  case Background::PLAIN_TABLE:
    if (white || name == "systemBackgroundColor")
      name = "tableBackgroundColor";
    break;
  case Background::INSET_GROUPED_TABLE:
  case Background::GROUPED_TABLE:
    // In XIBs the inset style keeps the color. A system color with these
    // values keeps its name.
    if ((storyboard || background == Background::GROUPED_TABLE) &&
        name.empty() && isGroupedGray(color)) {
      name = "systemGroupedBackgroundColor";
      color = getComponents(
          *findSystemColor("groupTableViewBackgroundColor"));
    }
    break;
  case Background::COLLECTION_VIEW:
  case Background::TEXT_VIEW:
    if (white)
      name = "systemBackgroundColor";
    break;
  case Background::VIEW:
    break;
  }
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

// A resource of a system color is read, but none of its values counts.
void readSystemResource(const nib::Pass &pass, const std::string &name) {
  const document::Node *resource = document::findResource(
      pass.document, "systemColor", name, pass.problems);
  const document::Node *color =
      resource ? readResourceColor(pass, *resource) : nullptr;
  if (!color)
    return;
  // Only the two kinds that Apple's ibtool writes into such a resource.
  document::Reader entry(*color, pass.problems);
  if (entry.text("colorSpace", "") != "custom")
    entry.refuse("colorSpace");
  const std::string custom = entry.text("customColorSpace", "");
  if (custom != "sRGB" && custom != "genericGamma22GrayColorSpace")
    entry.refuse("customColorSpace");
  std::vector<const char *> components = {"white"};
  if (custom == "sRGB")
    components = {"red", "green", "blue"};
  components.push_back("alpha");
  for (const char *attribute : components) {
    if (!entry.has(attribute))
      entry.refuse(attribute);
    entry.number(attribute, 0);
  }
}

// The attributes that name a system color. The first one of them that a <color>
// has counts.
const char *const SystemColorAttributes[] = {
    "systemColor", "xcode11CocoaTouchSystemColor", "cocoaTouchSystemColor"};

// The values of a system color come from the table, not from the document.
const SystemColor *readSystemColor(const nib::Pass &pass,
                                   document::Reader &reader,
                                   Components &color) {
  const char *attribute = nullptr;
  std::string name;
  const SystemColor *system = nullptr;
  for (const char *candidate : SystemColorAttributes) {
    if (!reader.has(candidate))
      continue;
    const std::string value = reader.text(candidate, "");
    const SystemColor *found = findSystemColor(value);
    // Those that do not count have to name a known color, too.
    if (!found)
      reader.refuse(candidate);
    if (!attribute) {
      attribute = candidate;
      name = value;
      system = found;
    }
  }
  if (!system)
    return nullptr;
  // Apple's ibtool does not look at components that stand beside the name.
  reader.text("colorSpace", "");
  reader.text("customColorSpace", "");
  for (const char *component : {"red", "green", "blue", "white", "alpha"})
    reader.number(component, 0);
  const bool legacy = std::string(attribute) != "systemColor";
  // Apple's ibtool writes no NIB with these three before iOS 17.0.
  const bool late = legacy && (name == "whiteColor" || name == "blackColor" ||
                               name == "clearColor") &&
                    pass.target.deployment < target::Version(17, 0);
  if ((system->cocoaTouchOnly && !legacy) || late) {
    reader.refuse(attribute);
    return nullptr;
  }
  if (!legacy)
    readSystemResource(pass, name);
  color = getComponents(*system);
  return system;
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
  // Apple's ibtool converts these three like the colors of views, but without
  // the ten digits of storyboards. It converts calibrated and device RGB of
  // the resources a little differently from that of views.
  const std::string space = entry.text("colorSpace", "");
  const std::string custom = entry.text("customColorSpace", "");
  if (space != "custom" ||
      (custom != "sRGB" && custom != "displayP3" &&
       custom != "genericGamma22GrayColorSpace")) {
    entry.refuse("colorSpace");
    return false;
  }
  return readValues(entry, true, true, color);
}

// Equal colors of one NIB are one object.
std::string getContent(const Components &color, const std::string &systemName,
                       const std::string &catalogName) {
  char text[128];
  std::snprintf(text, sizeof(text), "color %d %a %a %a %a ", color.gray,
                color.value[0], color.value[1], color.value[2], color.alpha);
  return text + systemName + " " + catalogName;
}

// The UIColor of these components, with the names that it has, if any.
resources::Object *makeUIColor(const Components &color,
                               const std::string &systemName,
                               const std::string &catalogName,
                               nib::Builder &builder) {
  resources::Object *&object =
      builder.getNamed(getContent(color, systemName, catalogName));
  if (object)
    return object;
  resources::Graph &graph = builder.getGraph();
  object = graph.make("UIColor", "UIColor");
  if (!systemName.empty())
    object->setObject("UISystemColorName", graph.text("NSString", systemName));
  if (!catalogName.empty()) {
    object->setObject("UIDynamicCatalogName",
                      graph.text("NSString", catalogName));
    object->setBoolean("UIDynamicCatalogUseNibBundle", true);
  }
  setColor(*object, color);
  return object;
}

// The components and the system color of a <color>; 'kind' says what it is.
bool readColor(const nib::Pass &pass, document::Reader &reader,
               Color::Kind &kind, std::string &name,
               const SystemColor *&system, Components &components) {
  kind = reader.has("name")        ? Color::NAMED
         : isSystemColor(reader.getNode()) ? Color::SYSTEM
                                 : Color::VALUES;
  name = reader.text("name", "");
  if (kind == Color::NAMED) {
    // Without colorMatched, Apple's ibtool converts the components.
    if (name.empty() || !pass.head.colorMatched) {
      reader.refuse("name");
      return false;
    }
    return readNamedColor(pass, reader, name, components);
  }
  if (kind == Color::SYSTEM) {
    system = readSystemColor(pass, reader, components);
    return system != nullptr;
  }
  return readValues(reader, pass.head.colorMatched, !pass.head.storyboard,
                    components);
}

// A UIColor that is not shared with others.
resources::Object *makeOwnColor(const Components &color,
                                nib::Builder &builder) {
  resources::Object *object = builder.getGraph().make("UIColor", "UIColor");
  setColor(*object, color);
  return object;
}

} // unnamed namespace

bool isSystemColor(const document::Node &color) {
  for (const char *attribute : SystemColorAttributes)
    if (document::findValue(color, attribute))
      return true;
  return false;
}

resources::Object *makeOwnColor(double red, double green, double blue,
                                double alpha, nib::Builder &builder) {
  Components color;
  color.value[0] = red;
  color.value[1] = green;
  color.value[2] = blue;
  color.alpha = alpha;
  return makeOwnColor(color, builder);
}

resources::Object *copyColorValues(const document::Node &node,
                                   nib::Builder &builder, double tintAlpha) {
  const nib::Pass &pass = builder.getPass();
  document::Reader reader(node, pass.problems);
  Color::Kind kind = Color::VALUES;
  std::string name;
  const SystemColor *system = nullptr;
  Components components;
  if (!readColor(pass, reader, kind, name, system, components))
    return nullptr;
  // Not measured: the copy of a named color, and of a gray that has a name as
  // a background.
  const bool tint = tintAlpha >= 0;
  const double white = components.value[0];
  if (kind == Color::NAMED ||
      (!tint && components.gray && (white == 0 || white == 1))) {
    reader.refuseElement(std::string("is not supported as the ") +
                         (tint ? "tint color" : "background") +
                         " of a button");
    return nullptr;
  }
  if (tint)
    components.alpha = tintAlpha;
  return makeOwnColor(components, builder);
}

resources::Object *makeCatalogColor(const std::string &name,
                                    nib::Builder &builder) {
  // What Apple's ibtool writes for these colors of AppKit, which are floats.
  Components color;
  color.alpha = 1;
  if (name == "systemBlueColor") {
    color.value[0] = static_cast<float>(-9.9484350357670337e-07);
    color.value[1] = static_cast<float>(0.533333420753479);
    color.value[2] = static_cast<float>(1.0000001192092896);
  } else if (name != "textColor") {
    return nullptr;
  }
  return makeUIColor(color, "", "", builder);
}

resources::Object *makeGrayColor(const std::string &name, double white,
                                 double alpha, nib::Builder &builder) {
  Components gray;
  gray.gray = true;
  gray.value[0] = white;
  gray.alpha = alpha;
  return makeUIColor(gray, name, "", builder);
}

bool isInheritedTint(const document::Node &color) {
  for (const char *candidate : SystemColorAttributes)
    for (const auto &attribute : color.getAttributes())
      if (attribute.first == candidate)
        return attribute.second == "tintColor";
  return false;
}

resources::Object *makeSystemColor(const std::string &name,
                                   nib::Builder &builder) {
  return makeUIColor(getComponents(*findSystemColor(name)), name, "", builder);
}

resources::Object *makeDefaultBackground(Background background,
                                         nib::Builder &builder) {
  if (background != Background::GROUPED_TABLE &&
      background != Background::INSET_GROUPED_TABLE)
    return nullptr;
  return makeUIColor(
      getComponents(*findSystemColor("groupTableViewBackgroundColor")),
      "systemGroupedBackgroundColor", "", builder);
}

Color makeColor(const document::Node &node, nib::Builder &builder,
                Background background) {
  const nib::Pass &pass = builder.getPass();
  document::Reader reader(node, pass.problems);
  Color result;
  std::string name;
  const SystemColor *system = nullptr;
  Components components;
  if (!readColor(pass, reader, result.kind, name, system, components))
    return result;

  const char *grayName = result.kind == Color::VALUES
                             ? getGrayName(components)
                             : nullptr;
  std::string systemName =
      system ? system->name : (grayName ? grayName : "");
  if (result.kind != Color::NAMED)
    replaceBackground(background, pass.head.storyboard, components,
                      systemName);

  result.object = makeUIColor(
      components, systemName,
      result.kind == Color::NAMED ? name : std::string(), builder);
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

const document::Node *getDocumentTint(const nib::Pass &pass) {
  if (!pass.head.storyboard)
    return nullptr;
  document::Reader root(pass.document.getRoot(), pass.problems);
  return root.child("color", "tintColor");
}

const document::Node *getRootTint(const document::Node &view,
                                  const nib::Pass &pass) {
  const document::Node *parent = view.getParent();
  if (!parent || !hasViewElement(parent->getName()) || view.getKey() != "view")
    return nullptr;
  for (const document::Node *child : view.getChildren())
    if (child->getName() == "color" && child->getKey() == "tintColor")
      return nullptr;
  return getDocumentTint(pass);
}

} // namespace uikit
