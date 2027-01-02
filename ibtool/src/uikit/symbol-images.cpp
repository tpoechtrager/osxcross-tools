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

const document::Choice ConfigurationTypes[] = {{"font", 0}, {nullptr, 0}};

resources::Object *makeConfiguration(nib::Builder &builder) {
  return builder.getGraph().make("UIImageSymbolConfiguration",
                                 "UIImageSymbolConfiguration");
}

// A <preferredSymbolConfiguration>, with a scale or for the font of a text
// style.
resources::Object *readConfiguration(const document::Node &node,
                                     nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  document::Reader reader(node, problems);
  resources::Graph &graph = builder.getGraph();
  resources::Object *configuration = makeConfiguration(builder);
  const bool scaled = reader.has("scale");
  if (scaled)
    configuration->setInteger("UISymbolScale",
                              reader.choice("scale", Scales, -1));
  if (!reader.has("configurationType")) {
    if (!scaled)
      reader.refuseElement("without a scale is not supported");
    return configuration;
  }
  reader.choice("configurationType", ConfigurationTypes, 0);
  const document::Node *font =
      reader.child("fontDescription", "fontDescription");
  if (!font) {
    reader.refuseElement("without a font is not supported");
    return configuration;
  }
  document::Reader description(*font, problems);
  const std::string style = description.text("style", "");
  if (const TextStyle *entry = findTextStyle(style)) {
    configuration->setInteger("UISymbolWeight", entry->symbolWeight);
    configuration->setObject("UITextStyle", graph.text("NSString", style));
  } else {
    description.refuse("style");
  }
  return configuration;
}

// The placeholder of a symbol. 'renderingMode' and 'scale', that of the
// image's own configuration, are 0 without one. Equal images of a NIB are one
// object with one configuration.
resources::Object *makeSymbol(const std::string &name, int64_t renderingMode,
                              int64_t scale, nib::Builder &builder) {
  resources::Object *&image =
      builder.getNamed("symbol " + std::to_string(renderingMode) + " " +
                       std::to_string(scale) + " " + name);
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
  bool symbol = false;

  if (const document::Node *node = reader.child("imageReference", "image")) {
    document::Reader reference(*node, problems);
    const std::string name = reference.text("image", "");
    if (reader.has("image") || reader.has("catalog"))
      reference.refuseElement("beside an image attribute is not supported");
    if (readSymbolName(reference, name, builder)) {
      const int64_t mode =
          reference.has("renderingMode")
              ? reference.choice("renderingMode", RenderingModes, 1)
              : 0;
      const int64_t scale =
          reference.has("symbolScale")
              ? reference.choice("symbolScale", Scales, -1)
              : 0;
      result.image = makeSymbol(name, mode, scale, builder);
      symbol = true;
    }
  } else if (reader.has("image") && reader.has("catalog")) {
    const std::string name = reader.text("image", "");
    if (readSymbolName(reader, name, builder)) {
      result.image = makeSymbol(name, 0, 0, builder);
      symbol = true;
    }
  } else if (reader.has("image")) {
    result.image = makeImage(reader, "image", builder);
  }

  if (symbol) {
    const char *const name = "preferredSymbolConfiguration";
    if (const document::Node *node = reader.child(name, name))
      result.configuration = readConfiguration(*node, builder);
  }
  return result;
}

} // namespace uikit
