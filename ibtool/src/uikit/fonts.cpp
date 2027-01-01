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

#include "uikit/fonts.h"

#include <cstdio>

namespace uikit {

namespace {

struct Weight {
  const char *type, *weight; // of the document; a null weight is none
  const char *name, *usage;
  int traits;
};

const Weight Weights[] = {
    {"system", nullptr, ".SFUI-Regular", "CTFontRegularUsage", 0},
    {"system", "ultraLight", ".SFUI-Ultralight", "CTFontUltraLightUsage", 16},
    {"system", "thin", ".SFUI-Thin", "CTFontThinUsage", 4},
    {"system", "light", ".SFUI-Light", "CTFontLightUsage", 8},
    {"system", "regular", ".SFUI-Regular", "CTFontRegularUsage", 0},
    {"system", "medium", ".SFUI-Medium", "CTFontMediumUsage", 0},
    {"system", "semibold", ".SFUI-Semibold", "CTFontDemiUsage", 2},
    {"system", "bold", ".SFUI-Bold", "CTFontEmphasizedUsage", 2},
    {"system", "heavy", ".SFUI-Heavy", "CTFontHeavyUsage", 2},
    {"system", "black", ".SFUI-Black", "CTFontBlackUsage", 2},
    {"boldSystem", nullptr, ".SFUI-Bold", "CTFontEmphasizedUsage", 2},
};

const TextStyle TextStyles[] = {
    {"UICTFontTextStyleTitle0", 31, 34, 4},
    {"UICTFontTextStyleTitle1", 25, 28, 4},
    {"UICTFontTextStyleTitle2", 19, 22, 4},
    {"UICTFontTextStyleTitle3", 17, 20, 4},
    {"UICTFontTextStyleHeadline", 14, 17, 6},
    {"UICTFontTextStyleBody", 14, 17, 4},
    {"UICTFontTextStyleCallout", 13, 16, 4},
    {"UICTFontTextStyleSubhead", 12, 15, 4},
    {"UICTFontTextStyleFootnote", 12, 13, 4},
    {"UICTFontTextStyleCaption1", 11, 12, 4},
    {"UICTFontTextStyleCaption2", 11, 11, 4},
};

resources::Object *makeDescriptor(const Weight &weight, double size,
                                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  // A bold font also names the usage that it stands in for.
  const bool bold = std::string(weight.usage) == "CTFontEmphasizedUsage";
  resources::Object *attributes = graph.dictionary(
      bold ? "NSMutableDictionary" : "NSDictionary");
  attributes->append(graph.text("NSString", "NSCTFontUIUsageAttribute"),
                     graph.text("NSString", weight.usage));
  if (bold)
    attributes->append(
        graph.text("NSString", "NSCTFontUIUsageOverrideAttribute"),
        graph.text("NSString", "CTFontBoldUsage"));
  attributes->append(graph.text("NSString", "NSFontSizeAttribute"),
                     graph.real(size));
  resources::Object *descriptor =
      graph.make("UIFontDescriptor", "UIFontDescriptor");
  descriptor->setObject("UIFontDescriptorAttributes", attributes);
  descriptor->setInteger("UIFontDescriptorOptions", 2147517444);
  return descriptor;
}

// Equal fonts of one NIB are one object. 'style' is null for a font with a
// size in points.
resources::Object *getFont(const Weight &weight, double size,
                           const char *style, nib::Builder &builder) {
  char key[128];
  std::snprintf(key, sizeof(key), "font %s %a %s", weight.usage, size,
                style ? style : "");
  resources::Object *&font = builder.getNamed(key);
  if (font)
    return font;
  resources::Graph &graph = builder.getGraph();
  font = graph.make("UIFont", "UIFont");
  resources::Object *name = graph.text("NSString", weight.name);
  font->setObject("UIFontName", name);
  if (style)
    font->setObject("UIIBTextStyle", graph.text("NSString", style));
  else
    font->setObject("UIFontDescriptor",
                    makeDescriptor(weight, size, builder));
  font->setNumber("UIFontPointSize", style ? 0 : size);
  font->setObject("UIFontTextStyleForScaling", nullptr);
  font->setNumber("UIFontPointSizeForScaling", 0);
  font->setNumber("UIFontMaximumPointSizeAfterScaling", 0);
  font->setInteger("UIFontTraits", weight.traits);
  font->setBoolean("UISystemFont", true);
  font->setObject("NSName", name);
  font->setNumber("NSSize", size);
  return font;
}

} // unnamed namespace

const TextStyle *findTextStyle(const std::string &name) {
  for (const TextStyle &style : TextStyles)
    if (name == style.name)
      return &style;
  return nullptr;
}

Font makeFont(document::Reader &reader, const char *key, int missing,
              nib::Builder &builder) {
  const document::Node *node = reader.child("fontDescription", key);
  if (!node)
    return Font{getFont(Weights[0], missing, nullptr, builder),
                static_cast<double>(missing)};
  document::Reader font(*node, builder.getPass().problems);

  if (font.has("style")) {
    const std::string style = font.text("style", "");
    if (const TextStyle *entry = findTextStyle(style)) {
      // The semibold style has the font of that weight.
      const Weight &weight = Weights[entry->symbolWeight == 6 ? 6 : 0];
      return Font{getFont(weight, entry->size, entry->name, builder),
                  static_cast<double>(entry->shrinkSize)};
    }
    font.refuse("style");
    return Font{nullptr, 0};
  }

  const std::string type = font.text("type", "");
  const std::string weight = font.text("weight", "");
  const double size = font.number("pointSize", 0);
  if (!(size > 0 && size <= 1000)) {
    font.refuse("pointSize");
    return Font{nullptr, 0};
  }
  for (const Weight &entry : Weights)
    if (type == entry.type &&
        weight == (entry.weight ? entry.weight : ""))
      return Font{getFont(entry, size, nullptr, builder), size};
  font.refuseElement("is not a font that is supported");
  return Font{nullptr, 0};
}

} // namespace uikit
