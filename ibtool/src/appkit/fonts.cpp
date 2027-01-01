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

// The system fonts by their metaFont and size, and fonts by their name.

#include "appkit/fonts.h"

#include <algorithm>
#include <iterator>
#include <string>

namespace appkit {

namespace {

// The sizes that were measured. Others are refused.
const int Sizes[] = {8,  9,  10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
                     20, 21, 22, 23, 24, 25, 26, 28, 30, 31, 32, 36,
                     48, 76};

// How the NSfFlags and the sharing of a metaFont depend on the size. A shared
// font is one object for all cells that have it, else each has its own.
enum class Rule {
  REGULAR, // the flags of the system font follow its size; shared
  BOLD,    // the same for the bold one
  FIXED,   // the same flags in every size; shared
  OWN      // the same flags; shared in one size only
};

int getRegularFlags(int size) {
  return size == 9 ? 3614 : size == 11 ? 3100 : size == 12 ? 4883 : 1044;
}

// The fonts of the text styles, with the name that the document gives them.
const struct {
  const char *style, *document, *usage;
  int size;
} TextStyles[] = {
    {"body", ".SFNS-Regular", "Body", 13},
    {"callout", ".SFNS-Regular", "Callout", 12},
    {"caption1", ".SFNS-Regular", "Caption1", 10},
    {"headline", ".SFNS-Bold", "Headline", 13},
    {"largeTitle", ".SFNS-Regular", "Title0", 26},
    {"subheadline", ".SFNS-Regular", "Subhead", 11},
    {"title1", ".SFNS-Regular", "Title1", 22},
    {"title2", ".SFNS-Regular", "Title2", 17},
    {"title3", ".SFNS-Regular", "Title3", 15},
};

const char RegularName[] = ".AppleSystemUIFont";
const char BoldName[] = ".AppleSystemUIFontBold";

struct Font {
  const char *metaFont;
  int standard; // the size without "size", 0 if Apple's ibtool writes none
  const char *name;
  Rule rule;
  int flags;  // of FIXED and OWN
  int shared; // the size of OWN that is shared
};

// Measured with Xcode 27.3. Without a size, Apple's ibtool writes a size that
// is no number for the weights of the system font.
const Font Fonts[] = {
    {"system", 13, RegularName, Rule::REGULAR, 0, 0},
    {"smallSystem", 11, RegularName, Rule::REGULAR, 0, 0},
    {"miniSystem", 9, RegularName, Rule::REGULAR, 0, 0},
    {"cellTitle", 12, RegularName, Rule::REGULAR, 0, 0},
    {"message", 13, RegularName, Rule::OWN, 1558, 13},
    {"menu", 13, RegularName, Rule::OWN, 1301, 13},
    {"controlContent", 12, RegularName, Rule::OWN, 2586, 12},
    {"label", 10, RegularName, Rule::OWN, 2843, 10},
    {"palette", 11, RegularName, Rule::OWN, 1815, 11},
    {"toolTip", 11, RegularName, Rule::OWN, 2329, 11},
    {"menuBar", 14, RegularName, Rule::OWN, 4112, 13},
    {"systemBold", 13, BoldName, Rule::BOLD, 0, 0},
    {"smallSystemBold", 11, BoldName, Rule::BOLD, 0, 0},
    {"miniSystemBold", 9, BoldName, Rule::BOLD, 0, 0},
    {"systemUltraLight", 0, ".AppleSystemUIFontUltraLight", Rule::FIXED, 5140,
     0},
    {"systemThin", 0, ".AppleSystemUIFontThin", Rule::FIXED, 5396, 0},
    {"systemLight", 0, ".AppleSystemUIFontLight", Rule::FIXED, 5652, 0},
    {"systemMedium", 0, ".AppleSystemUIFontMedium", Rule::FIXED, 5908, 0},
    {"systemSemibold", 0, ".AppleSystemUIFontDemi", Rule::FIXED, 6164, 0},
    {"systemHeavy", 0, ".AppleSystemUIFontHeavy", Rule::FIXED, 6424, 0},
    {"systemBlack", 0, ".AppleSystemUIFontBlack", Rule::FIXED, 6680, 0},
};

// Fonts of macOS that a document names, with their NSfFlags. Apple's ibtool
// writes the system font for one that its machine does not have.
const struct {
  const char *name;
  int flags;
} NamedFonts[] = {
    {"Courier", 16},           {"Courier-Oblique", 80},
    {"Helvetica", 16},         {"HelveticaNeue", 16},
    {"HelveticaNeue-Bold", 16}, {"HelveticaNeue-Light", 16},
    {"HelveticaNeue-Thin", 16}, {"LucidaGrande", 16},
    {"LucidaGrande-Bold", 16},  {"Menlo-Bold", 16},
    {"Menlo-Regular", 16},      {"Monaco", 16},
};

// The heights of a line, of the measured fonts only.
int getLineHeight(const std::string &name, double size) {
  const struct {
    const char *name;
    int size, height;
  } heights[] = {
      {RegularName, 9, 13},     {RegularName, 10, 15},
      {RegularName, 11, 16},    {RegularName, 12, 17},
      {RegularName, 13, 18},    {RegularName, 14, 19},
      {RegularName, 15, 21},    {RegularName, 18, 23},
      {RegularName, 24, 30},    {BoldName, 13, 18},
      {"Helvetica", 12, 16},    {"LucidaGrande", 13, 18},
      {"Menlo-Regular", 11, 15},
  };
  for (const auto &entry : heights)
    if (name == entry.name && size == entry.size)
      return entry.height;
  return 0;
}

// The size of the default font of a button.
const int ButtonSize = 13;

resources::Object *makeFont(const char *name, int size, int flags,
                            nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *object = graph.make("NSFont", "NSFont");
  object->setObject("NSName", graph.text("NSString", name));
  object->setNumber("NSSize", size);
  object->setInteger("NSfFlags", flags);
  return object;
}

// One object for each text style in a NIB.
resources::Object *makeTextStyleFont(const std::string &style,
                                     const std::string &name,
                                     nib::Builder &builder) {
  for (const auto &entry : TextStyles) {
    if (style != entry.style || name != entry.document)
      continue;
    resources::Object *&font = builder.getNamed("textStyle:" + style);
    if (font)
      return font;
    resources::Graph &graph = builder.getGraph();
    font = graph.make("NSFont", "NSFont");
    font->setObject("NSName",
                    graph.text("NSString", name == ".SFNS-Bold" ? BoldName
                                                                : RegularName));
    font->setNumber("NSSize", entry.size);
    font->setInteger("NSfFlags", 16);
    resources::Object *attributes = graph.dictionary("NSDictionary");
    attributes->append(
        graph.text("NSString", "NSCTFontSizeCategoryAttribute"),
        graph.integer(3));
    attributes->append(
        graph.text("NSString", "NSCTFontUIUsageAttribute"),
        graph.text("NSString",
                   std::string("UICTFontTextStyle") + entry.usage));
    attributes->append(graph.text("NSString", "NSFontSizeAttribute"),
                       graph.real(entry.size));
    resources::Object *descriptor =
        graph.make("NSFontDescriptor", "NSFontDescriptor");
    descriptor->setObject("NSFontDescriptorAttributes", attributes);
    descriptor->setInteger("NSFontDescriptorOptions", 2147517444);
    font->setObject("NSTextStyleDescriptor", descriptor);
    font->setBoolean("NSHasWidth", false);
    return font;
  }
  return nullptr;
}

} // unnamed namespace

resources::Object *makeSystemFont(const char *name, int size, int flags,
                                  nib::Builder &builder) {
  resources::Object *&object = builder.getNamed(
      std::string("font:") + name + ":" + std::to_string(size) + ":" +
      std::to_string(flags));
  if (!object)
    object = makeFont(name, size, flags, builder);
  return object;
}

resources::Object *makeHeaderFont(nib::Builder &builder) {
  return makeTextStyleFont("subheadline", ".SFNS-Regular", builder);
}

resources::Object *readFont(document::Reader &reader, int standardFlags,
                            nib::Builder &builder, int *lineHeight,
                            const char *key) {
  // Text styles and the font of the appearance were not measured.
  const auto measure = [lineHeight](const char *name, double size) {
    if (lineHeight)
      *lineHeight = getLineHeight(name, size);
  };
  const document::Node *node = reader.child("font", key);
  if (!node) {
    reader.refuseElement("without a font is not supported");
    return nullptr;
  }
  document::Reader font(*node, builder.getPass().problems);
  // The font that follows the appearance, measured for text fields, whatever
  // the size of the control. A button with it got another object.
  if (!standardFlags && !font.has("metaFont") &&
      font.flag("usesAppearanceFont", false)) {
    resources::Object *&shared = builder.getNamed("appearanceFont");
    if (!shared) {
      shared = makeFont(RegularName, ButtonSize, ButtonFontFlags, builder);
      shared->setBoolean("NSFontUsesAppearanceFontSize", true);
    }
    return shared;
  }
  if (font.has("textStyle")) {
    const std::string style = font.text("textStyle", "");
    if (resources::Object *object =
            makeTextStyleFont(style, font.text("name", ""), builder))
      return object;
    font.refuseElement("with this textStyle and name is not supported");
    return nullptr;
  }
  const bool sized = font.has("size");
  const double size = font.number("size", 0);
  const bool measured =
      std::find(std::begin(Sizes), std::end(Sizes), size) != std::end(Sizes);
  if (!font.has("metaFont") && font.has("name")) {
    const std::string name = font.text("name", "");
    for (const auto &entry : NamedFonts)
      if (name == entry.name && measured) {
        measure(entry.name, size);
        return makeSystemFont(entry.name, static_cast<int>(size), entry.flags,
                              builder);
      }
    font.refuseElement("with this name and size is not supported");
    return nullptr;
  }

  const std::string metaFont = font.text("metaFont", "");
  for (const Font &entry : Fonts) {
    if (metaFont != entry.metaFont)
      continue;
    if (sized ? !measured : !entry.standard)
      break;
    const int at = sized ? static_cast<int>(size) : entry.standard;
    measure(entry.name, at);
    // A cell with a default font of the system in this size has that font.
    if (standardFlags && entry.name == RegularName && at == ButtonSize)
      return makeSystemFont(entry.name, at, standardFlags, builder);
    switch (entry.rule) {
    case Rule::REGULAR:
      return makeSystemFont(entry.name, at, getRegularFlags(at), builder);
    case Rule::BOLD:
      return makeSystemFont(entry.name, at,
                            at == 9    ? 3871
                            : at == 11 ? 3357
                                       : 2072,
                            builder);
    case Rule::FIXED:
      return makeSystemFont(entry.name, at, entry.flags, builder);
    case Rule::OWN:
      // "message" of size 12 is the system font of that size.
      if (at == 12 && metaFont == "message")
        return makeSystemFont(entry.name, at, getRegularFlags(at), builder);
      if (at == entry.shared)
        return makeSystemFont(entry.name, at, entry.flags, builder);
      return makeFont(entry.name, at, entry.flags, builder);
    }
  }
  font.refuseElement("with this metaFont and size is not supported");
  return nullptr;
}

} // namespace appkit
