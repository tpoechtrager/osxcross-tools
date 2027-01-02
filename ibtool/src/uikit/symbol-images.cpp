/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "uikit/symbol-images.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "document/resources.h"
#include "uikit/fonts.h"
#include "uikit/image-views.h"

namespace uikit {

namespace {

const document::Choice Scales[] = {
    {"default", -1}, {"small", 1}, {"medium", 2}, {"large", 3}, {nullptr, 0}};

const document::Choice RenderingModes[] = {
    {"original", 1}, {"template", 2}, {nullptr, 0}};

enum ConfigurationType { FONT_TYPE, POINT_SIZE_TYPE };

const document::Choice ConfigurationTypes[] = {
    {"font", FONT_TYPE}, {"pointSize", POINT_SIZE_TYPE}, {nullptr, 0}};

const document::Choice Weights[] = {
    {"unspecified", 0}, {"ultraLight", 1}, {"thin", 2},  {"light", 3},
    {"regular", 4},     {"medium", 5},     {"semibold", 6}, {"bold", 7},
    {"heavy", 8},       {"black", 9},      {nullptr, 0}};

resources::Object *makeConfiguration(nib::Builder &builder) {
  return builder.getGraph().make("UIImageSymbolConfiguration",
                                 "UIImageSymbolConfiguration");
}

// The point size and the weight of a configuration of the type "pointSize".
void readPointSize(document::Reader &reader, resources::Object &configuration) {
  if (reader.has("pointSize")) {
    // Apple's ibtool leaves a size of 0 out.
    const double size = reader.number("pointSize", 0);
    if (size > 0)
      configuration.setNumber("UIPointSize", size);
    else
      reader.refuse("pointSize");
  }
  if (reader.has("weight"))
    if (const int64_t weight = reader.choice("weight", Weights, 0))
      configuration.setInteger("UISymbolWeight", weight);
}

// The weight and the text style of a configuration of the type "font".
void readFont(document::Reader &reader, resources::Object &configuration,
              nib::Builder &builder) {
  const document::Node *font =
      reader.child("fontDescription", "fontDescription");
  if (!font) {
    reader.refuseElement("without a font is not supported");
    return;
  }
  document::Reader description(*font, builder.getPass().problems);
  const std::string style = description.text("style", "");
  if (const TextStyle *entry = findTextStyle(style)) {
    configuration.setInteger("UISymbolWeight", entry->symbolWeight);
    configuration.setObject("UITextStyle",
                            builder.getGraph().text("NSString", style));
  } else {
    description.refuse("style");
  }
}

// A <preferredSymbolConfiguration>: a scale, a point size and a weight, or the
// font of a text style. Null for an empty element, for which Apple's ibtool
// writes nothing.
resources::Object *readConfiguration(const document::Node &node,
                                     nib::Builder &builder) {
  document::Reader reader(node, builder.getPass().problems);
  const bool scaled = reader.has("scale");
  const bool typed = reader.has("configurationType");
  if (!scaled && !typed)
    return nullptr;
  resources::Object *configuration = makeConfiguration(builder);
  if (scaled)
    configuration->setInteger("UISymbolScale",
                              reader.choice("scale", Scales, -1));
  if (!typed)
    return configuration;
  if (reader.choice("configurationType", ConfigurationTypes, FONT_TYPE) ==
      POINT_SIZE_TYPE)
    readPointSize(reader, *configuration);
  else
    readFont(reader, *configuration, builder);
  return configuration;
}

// The "variableValue" of a symbol, null without one.
std::unique_ptr<double> readVariableValue(document::Reader &reader) {
  if (!reader.has("variableValue"))
    return nullptr;
  const double value = reader.number("variableValue", 0);
  // Apple writes 0 or -0 for the image that 0 and -0 share, so -0 is refused.
  if (std::signbit(value) || value > 1)
    reader.refuse("variableValue");
  return std::unique_ptr<double>(new double(value));
}

// Apple's ibtool keeps values apart that differ as doubles, so the text has
// every digit.
std::string getValueKey(const std::unique_ptr<double> &variableValue) {
  if (!variableValue)
    return "-";
  char text[32];
  std::snprintf(text, sizeof text, "%.17g", *variableValue);
  return text;
}

// The placeholder of a symbol. 'renderingMode' and 'scale', that of the
// image's own configuration, are 0 without one. Equal images of a NIB are one
// object with one configuration.
resources::Object *makeSymbol(const std::string &name, int64_t renderingMode,
                              int64_t scale,
                              const std::unique_ptr<double> &variableValue,
                              nib::Builder &builder) {
  resources::Object *&image = builder.getNamed(
      "symbol " + std::to_string(renderingMode) + " " + std::to_string(scale) +
      " " + getValueKey(variableValue) + " " + name);
  if (image)
    return image;
  resources::Graph &graph = builder.getGraph();
  resources::Object *configuration = nullptr;
  if (scale) {
    configuration = makeConfiguration(builder);
    configuration->setInteger("UISymbolScale", scale);
  }
  image = graph.make("UIImageNibPlaceholder", "UIImageNibPlaceholder");
  image->setNumber("UIImageWidth", 0);
  image->setNumber("UIImageHeight", 0);
  resources::Object *text = graph.text("NSString", name);
  image->setObject("UIResourceName", text);
  image->setObject("UISystemSymbolResourceName", text);
  if (variableValue)
    image->setNumber("UIImageVariableValue", *variableValue);
  if (renderingMode)
    image->setInteger("UIRenderingMode", renderingMode);
  image->setObject("UISymbolImageConfiguration", configuration);
  image->setObject("UIResourceCatalogName", nullptr);
  return image;
}

// Whether 'reader' names a symbol of the system with "catalog" in a way that is
// supported. Apple's ibtool writes two NIBs for one below iOS 14.0.
bool readSymbolName(document::Reader &reader, const std::string &name,
                    nib::Builder &builder) {
  const nib::Pass &pass = builder.getPass();
  if (reader.text("catalog", "") != "system" || name.empty() ||
      pass.target.deployment < target::Version(14, 0)) {
    reader.refuse("catalog");
    return false;
  }
  // The size of the resource changes nothing.
  if (const document::Node *resource = document::findResource(
          pass.document, "image", name, pass.problems)) {
    document::Reader entry(*resource, pass.problems);
    if (entry.text("catalog", "") != "system")
      entry.refuse("catalog");
  }
  return true;
}

} // unnamed namespace

resources::Object *makeImageConfiguration(const document::Node &node,
                                          nib::Builder &builder) {
  return readConfiguration(node, builder);
}

StateImage makeStateImage(document::Reader &reader, nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  StateImage result = {nullptr, nullptr};

  if (const document::Node *node = reader.child("imageReference", "image")) {
    document::Reader reference(*node, problems);
    const std::string name = reference.text("image", "");
    if (reader.has("image") || reader.has("catalog"))
      reference.refuseElement("beside an image attribute is not supported");
    const int64_t mode =
        reference.has("renderingMode")
            ? reference.choice("renderingMode", RenderingModes, 1)
            : 0;
    const int64_t scale = reference.has("symbolScale")
                              ? reference.choice("symbolScale", Scales, -1)
                              : 0;
    // Apple's ibtool ignores both for an image without a catalog.
    if (!reference.has("catalog"))
      result.image = makeImage(reference, "image", builder);
    else if (readSymbolName(reference, name, builder))
      result.image = makeSymbol(name, mode, scale,
                                readVariableValue(reference), builder);
  } else if (reader.has("image") && reader.has("catalog")) {
    const std::string name = reader.text("image", "");
    if (readSymbolName(reader, name, builder))
      result.image = makeSymbol(name, 0, 0, nullptr, builder);
  } else if (reader.has("image")) {
    result.image = makeImage(reader, "image", builder);
  }

  // Symbol configurations exist since iOS 13; below 14.0 Apple's ibtool writes
  // two NIBs for a symbol, and no other image was measured there.
  if (result.image &&
      builder.getPass().target.deployment >= target::Version(14, 0)) {
    const char *const name = "preferredSymbolConfiguration";
    if (const document::Node *node = reader.child(name, name))
      result.configuration = readConfiguration(*node, builder);
  }
  return result;
}

} // namespace uikit
