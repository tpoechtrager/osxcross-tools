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
  const char *name;
  const char *usage; // null: a font that is named, not one of the system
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
    {"italicSystem", nullptr, ".SFUI-RegularItalic", "CTFontObliqueUsage", 1},
};

// The fonts that a document names and that Apple's ibtool finds, with their
// families. It writes one that it does not find with other options.
const struct {
  Weight font;
  const char *family;
} NamedFonts[] = {
    {{nullptr, nullptr, "CourierNewPSMT", nullptr, 0}, "Courier New"},
    {{nullptr, nullptr, "Georgia", nullptr, 0}, "Georgia"},
    {{nullptr, nullptr, "Georgia-Bold", nullptr, 2}, "Georgia"},
    {{nullptr, nullptr, "HelveticaNeue", nullptr, 0}, "Helvetica Neue"},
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

resources::Object *makeDescriptor(const Weight &weight,
                                  resources::Object *name, double size,
                                  int64_t options, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  // A bold font also names the usage that it stands in for.
  const bool bold =
      weight.usage && std::string(weight.usage) == "CTFontEmphasizedUsage";
  resources::Object *attributes = graph.dictionary(
      bold ? "NSMutableDictionary" : "NSDictionary");
  // An italic font names its trait, too.
  if (weight.usage && std::string(weight.usage) == "CTFontObliqueUsage") {
    resources::Object *traits = graph.dictionary("NSDictionary");
    traits->append(graph.text("NSString", "NSCTFontSymbolicTrait"),
                   graph.integer(1));
    attributes->append(graph.text("NSString", "NSCTFontTraitsAttribute"),
                       traits);
  }
  if (weight.usage)
    attributes->append(graph.text("NSString", "NSCTFontUIUsageAttribute"),
                       graph.text("NSString", weight.usage));
  else
    attributes->append(graph.text("NSString", "NSFontNameAttribute"), name);
  if (bold)
    attributes->append(
        graph.text("NSString", "NSCTFontUIUsageOverrideAttribute"),
        graph.text("NSString", "CTFontBoldUsage"));
  attributes->append(graph.text("NSString", "NSFontSizeAttribute"),
                     graph.real(size));
  resources::Object *descriptor =
      graph.make("UIFontDescriptor", "UIFontDescriptor");
  descriptor->setObject("UIFontDescriptorAttributes", attributes);
  descriptor->setInteger("UIFontDescriptorOptions", options);
  return descriptor;
}

// Equal fonts of one NIB are one object. 'style' is null for a font with a
// size in points. 'plain' is the font of a label with an empty attributed
// string, whose descriptor has no options.
resources::Object *getFont(const Weight &weight, double size,
                           const char *style, nib::Builder &builder,
                           bool plain = false) {
  char key[128];
  std::snprintf(key, sizeof(key), "font %s %a %s%s", weight.name, size,
                style ? style : "", plain ? " plain" : "");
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
                    makeDescriptor(weight, name, size,
                                   plain            ? 0
                                   : weight.usage ? 2147517444
                                                  : 2147483648,
                                   builder));
  font->setNumber("UIFontPointSize", style ? 0 : size);
  font->setObject("UIFontTextStyleForScaling", nullptr);
  font->setNumber("UIFontPointSizeForScaling", 0);
  font->setNumber("UIFontMaximumPointSizeAfterScaling", 0);
  font->setInteger("UIFontTraits", weight.traits);
  font->setBoolean("UISystemFont", weight.usage != nullptr);
  font->setObject("NSName", name);
  font->setNumber("NSSize", size);
  return font;
}

// UIKit has no text style of this name (it calls it "Subhead"), but documents
// do. Apple's ibtool writes a font without name and size for one, a new object
// for each use. What it writes for a smallest size or factor then differs from
// other fonts, so a label with one is refused (shrink size 0).
const char *const UnknownStyle = "UICTFontTextStyleSubheadline";

resources::Object *makeUnknownStyleFont(nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *descriptor =
      graph.make("UIFontDescriptor", "UIFontDescriptor");
  descriptor->setObject("UIFontDescriptorAttributes", nullptr);
  descriptor->setInteger("UIFontDescriptorOptions", 0);
  resources::Object *font = graph.make("UIFont", "UIFont");
  font->setObject("UIFontName", nullptr);
  font->setObject("UIFontDescriptor", descriptor);
  font->setNumber("UIFontPointSize", 0);
  font->setObject("UIFontTextStyleForScaling", nullptr);
  font->setNumber("UIFontPointSizeForScaling", 0);
  font->setNumber("UIFontMaximumPointSizeAfterScaling", 0);
  font->setInteger("UIFontTraits", 0);
  font->setBoolean("UISystemFont", false);
  font->setObject("NSName", nullptr);
  font->setNumber("NSSize", 0);
  return font;
}

} // unnamed namespace

resources::Object *makeSystemFontObject(const char *weight, double size,
                                        nib::Builder &builder) {
  const std::string name = weight ? weight : "";
  for (const Weight &entry : Weights)
    if (std::string(entry.type) == "system" &&
        name == (entry.weight ? entry.weight : ""))
      return getFont(entry, size, nullptr, builder);
  return nullptr;
}

resources::Object *makeEmptyTextFont(double size, nib::Builder &builder) {
  return getFont(Weights[0], size, nullptr, builder, true);
}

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
    if (style == UnknownStyle)
      return Font{makeUnknownStyleFont(builder), 0};
    if (const TextStyle *entry = findTextStyle(style)) {
      // The semibold style has the font of that weight.
      const Weight &weight = Weights[entry->symbolWeight == 6 ? 6 : 0];
      return Font{getFont(weight, entry->size, entry->name, builder),
                  static_cast<double>(entry->shrinkSize)};
    }
    font.refuse("style");
    return Font{nullptr, 0};
  }

  if (font.has("name")) {
    const std::string name = font.text("name", "");
    const std::string family = font.text("family", "");
    const double size = font.number("pointSize", 0);
    if (!(size > 0 && size <= 1000)) {
      font.refuse("pointSize");
      return Font{nullptr, 0};
    }
    // The name that a document has for the system font.
    if (name == ".AppleSystemUIFont" && family == name)
      return Font{getFont(Weights[0], size, nullptr, builder), size};
    for (const auto &entry : NamedFonts)
      if (name == entry.font.name && family == entry.family)
        return Font{getFont(entry.font, size, nullptr, builder), size};
    font.refuseElement("is not a font that is supported");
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
