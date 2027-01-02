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

// What Apple's ibtool writes for the attributed text of a label and for an
// attributed title of a button, measured for iOS 12.0 and 17.0.

#include "uikit/attributed-text.h"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "shared/values.h"
#include "uikit/colors.h"
#include "uikit/fonts.h"

namespace uikit {

namespace {

// NSTextAlignment of AppKit, which the paragraph styles have.
enum Alignment { LEFT = 0, RIGHT = 1, CENTER = 2, JUSTIFIED = 3, NATURAL = 4 };

const document::Choice Alignments[] = {
    {"left", LEFT},           {"right", RIGHT},     {"center", CENTER},
    {"justified", JUSTIFIED}, {"natural", NATURAL}, {nullptr, 0}};

const document::Choice LineBreaks[] = {
    {"wordWrapping", 0},     {"charWrapping", 1},   {"clipping", 2},
    {"truncatingHead", 3},   {"truncatingTail", 4}, {"truncatingMiddle", 5},
    {nullptr, 0}};

const document::Choice Flags[] = {{"NO", 0}, {"YES", 1}, {nullptr, 0}};

// A <paragraphStyle> as the document has it.
struct Paragraph {
  bool present = false;
  int64_t alignment = NATURAL, lineBreak = 0;
  double lineHeight = 0;
  // Neither changes what is written.
  double tightening = 0;
  int64_t allowsTightening = -1;

  bool operator==(const Paragraph &other) const {
    return present == other.present && alignment == other.alignment &&
           lineBreak == other.lineBreak && lineHeight == other.lineHeight &&
           tightening == other.tightening &&
           allowsTightening == other.allowsTightening;
  }
};

// The attributes of a fragment. Colors and fonts are one object each for equal
// ones.
struct Style {
  resources::Object *color = nullptr, *font = nullptr;
  double fontSize = 0;
  int64_t underline = -1; // none
  Paragraph paragraph;

  bool operator==(const Style &other) const {
    return color == other.color && font == other.font &&
           underline == other.underline && paragraph == other.paragraph;
  }
};

struct Fragment {
  std::string text;
  Style style;
};

struct Run {
  size_t length, style; // UTF-16 units and the index of the dictionary
};

void readColor(const document::Node &node, nib::Builder &builder,
               resources::Object *&color) {
  if (!document::findValue(node, "name")) {
    color = makeForegroundColor(node, builder);
    return;
  }
  // A color of a catalog; named colors of the document were not measured.
  document::Reader reader(node, builder.getPass().problems);
  reader.expect("catalog", "System");
  reader.expect("colorSpace", "catalog");
  color = makeCatalogColor(reader.text("name", ""), builder);
  if (!color)
    reader.refuse("name");
}

// The system font of a size, as the editor writes it into a <font>.
void readFont(const document::Node &node, nib::Builder &builder,
              Style &style) {
  document::Reader font(node, builder.getPass().problems);
  const std::string meta = font.text("metaFont", "");
  const char *weight = nullptr;
  // The size of the font of a cell title is that of the system.
  double size = meta == "cellTitle" ? 12 : 0;
  if (meta == "systemBold")
    weight = "bold";
  else if (meta == "systemSemibold")
    weight = "semibold";
  else if (meta == "systemMedium")
    weight = "medium";
  else if (meta == "systemLight")
    weight = "light";
  else if (meta != "system" && meta != "cellTitle") {
    font.refuseElement("is not a font that is supported");
    font.skip();
    return;
  }
  if (meta != "cellTitle")
    size = font.number("size", 0);
  if (!(size > 0 && size <= 1000)) {
    font.refuse("size");
    return;
  }
  style.font = makeSystemFontObject(weight, size, builder);
  style.fontSize = size;
}

void readParagraph(const document::Node &node, nib::Builder &builder,
                   bool label, Paragraph &paragraph) {
  document::Reader reader(node, builder.getPass().problems);
  paragraph.present = true;
  paragraph.alignment = reader.choice("alignment", Alignments, NATURAL);
  paragraph.lineBreak = reader.choice("lineBreakMode", LineBreaks, 0);
  // A button writes its line break mode; only the usual one was measured.
  if (!label && paragraph.lineBreak != 0)
    reader.refuse("lineBreakMode");
  if (reader.has("baseWritingDirection"))
    reader.expect("baseWritingDirection", "natural");
  if (label && reader.has("lineHeightMultiple")) {
    paragraph.lineHeight = reader.number("lineHeightMultiple", 0);
    if (!(paragraph.lineHeight >= 0 && paragraph.lineHeight <= 1000))
      reader.refuse("lineHeightMultiple");
  }
  paragraph.tightening = reader.number("tighteningFactorForTruncation", 0);
  paragraph.allowsTightening =
      reader.choice("allowsDefaultTighteningForTruncation", Flags, -1);
}

Style readStyle(document::Reader &fragment, bool label,
                nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  Style style;
  const document::Node *node = fragment.child("attributes", "");
  if (!node)
    return style;
  document::Reader attributes(*node, problems);
  if (const document::Node *color = attributes.child("color", "NSColor"))
    readColor(*color, builder, style.color);
  if (const document::Node *font = attributes.child("font", "NSFont"))
    readFont(*font, builder, style);
  if (const document::Node *paragraph =
          attributes.child("paragraphStyle", "NSParagraphStyle"))
    readParagraph(*paragraph, builder, label, style.paragraph);
  if (const document::Node *underline =
          attributes.child("integer", "NSUnderline")) {
    document::Reader value(*underline, problems);
    style.underline = value.integer("value", -1);
    if (style.underline < 0 || style.underline > 0xffff)
      value.refuse("value");
  }
  // Apple's ibtool does not write the color of an underline.
  if (const document::Node *color =
          attributes.child("color", "NSUnderlineColor")) {
    resources::Object *ignored = nullptr;
    readColor(*color, builder, ignored);
  }
  return style;
}

// The fragments that have text; the others change nothing.
std::vector<Fragment> readFragments(const document::Node &node, bool label,
                                    nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  document::Reader string(node, problems);
  std::vector<Fragment> fragments;
  for (const document::Node *child : node.getChildren()) {
    document::Reader fragment(*child, problems);
    if (child->getName() != "fragment") {
      fragment.refuseElement("in an attributed string is not supported");
      fragment.skip();
      continue;
    }
    Fragment entry;
    entry.text = fragment.string("content", "");
    entry.style = readStyle(fragment, label, builder);
    if (!entry.text.empty())
      fragments.push_back(entry);
  }
  return fragments;
}

// A label with fragments of several styles gives all of them its shadow and
// the paragraph style of the first that has one. False if the rest of that
// was not measured.
bool unifyParagraphs(std::vector<Fragment> &fragments, bool &several) {
  several = false;
  const Paragraph *first = nullptr;
  bool differ = false;
  for (const Fragment &fragment : fragments) {
    several = several || !(fragment.style == fragments[0].style);
    const Paragraph &paragraph = fragment.style.paragraph;
    if (!paragraph.present)
      continue;
    if (!first)
      first = &paragraph;
    else if (!(paragraph == *first))
      differ = true;
    if (paragraph.tightening != first->tightening ||
        paragraph.allowsTightening != first->allowsTightening)
      return false;
  }
  if (!first)
    return true;
  if (differ && !fragments[0].style.paragraph.present)
    return false;
  const Paragraph unified = *first;
  for (Fragment &fragment : fragments)
    fragment.style.paragraph = unified;
  return true;
}

size_t countUnits(const std::string &text) {
  size_t units = 0;
  for (const char c : text) {
    const unsigned char byte = c;
    // A character outside of the BMP takes two.
    if (byte < 0x80 || byte >= 0xc0)
      units += byte >= 0xf0 ? 2 : 1;
  }
  return units;
}

// The NSParagraphStyle of a button.
resources::Object *makeButtonParagraph(const Paragraph &paragraph,
                                       nib::Builder &builder) {
  resources::Object *result =
      builder.getGraph().make("NSParagraphStyle", "NSParagraphStyle");
  if (paragraph.alignment != LEFT)
    result->setInteger("NSAlignment", paragraph.alignment);
  result->setObject("NSTabStops", nullptr);
  return result;
}

// The NSMutableParagraphStyle of a label.
resources::Object *makeLabelParagraph(const Paragraph &paragraph,
                                      int64_t lineBreak,
                                      nib::Builder &builder) {
  resources::Object *result = builder.getGraph().make(
      "NSMutableParagraphStyle", "NSMutableParagraphStyle");
  if (paragraph.alignment != LEFT)
    result->setInteger("NSAlignment", paragraph.alignment);
  if (lineBreak != 0)
    result->setInteger("NSLineBreakMode", lineBreak);
  if (paragraph.lineHeight != 0)
    result->setNumber("NSLineHeightMultiple", paragraph.lineHeight);
  result->setObject("NSTabStops", nullptr);
  result->setInteger("NSLineBreakStrategy", 65535);
  return result;
}

// The objects that a string of a label has once for all its attributes, made
// when the first new attributes need them.
struct Shared {
  resources::Object *paragraph = nullptr, *shadow = nullptr;
};

// The shadow of a label, which has the usual offset and no color.
resources::Object *makeShadow(nib::Builder &builder) {
  resources::Object *shadow = builder.getGraph().make("NSShadow", "NSShadow");
  shadow->setNumber("NSShadowVert", 1);
  shadow->setObject("NSShadowColor", nullptr);
  return shadow;
}

// The attributes of a fragment in the NIB; equal ones of a NIB are one
// object. 'lineBreak' is that of the label, negative for a button, whose
// attributes each have a paragraph style of their own.
resources::Object *makeAttributes(const Style &style, bool shadow,
                                  int64_t lineBreak, Shared &shared,
                                  nib::Builder &builder) {
  const Paragraph &paragraph = style.paragraph;
  char key[192];
  std::snprintf(key, sizeof(key), "text attributes %p %p %d %d %d %d %d %a",
                static_cast<void *>(style.color),
                static_cast<void *>(style.font),
                static_cast<int>(style.underline), shadow,
                paragraph.present ? static_cast<int>(lineBreak) : 0,
                paragraph.present,
                static_cast<int>(paragraph.alignment), paragraph.lineHeight);
  resources::Object *&attributes = builder.getNamed(key);
  if (attributes)
    return attributes;
  resources::Graph &graph = builder.getGraph();
  attributes = graph.dictionary("NSDictionary");
  const auto add = [&](const char *name, resources::Object *value) {
    if (value)
      attributes->append(graph.text("NSString", name), value);
  };
  add("NSColor", style.color);
  add("NSFont", style.font);
  if (paragraph.present) {
    if (lineBreak < 0)
      add("NSParagraphStyle", makeButtonParagraph(paragraph, builder));
    else {
      if (!shared.paragraph)
        shared.paragraph = makeLabelParagraph(paragraph, lineBreak, builder);
      add("NSParagraphStyle", shared.paragraph);
    }
  }
  if (shadow) {
    if (!shared.shadow)
      shared.shadow = makeShadow(builder);
    add("NSShadow", shared.shadow);
  }
  if (style.underline >= 0) {
    resources::Object *&value = builder.getNamed(
        "underline " + std::to_string(style.underline));
    if (!value)
      value = graph.integer(style.underline);
    add("NSUnderline", value);
  }
  return attributes;
}

// The string of the text alone; equal ones of a NIB are one object.
resources::Object *makeString(const std::string &text, nib::Builder &builder) {
  resources::Object *&string = builder.getNamed("attributed string " + text);
  if (!string)
    string = builder.getGraph().text("NSString", text);
  return string;
}

bool makeText(document::Reader &reader, const char *key, bool label,
              int64_t lineBreak, nib::Builder &builder,
              AttributedText &result) {
  const document::Node *node = reader.child("attributedString", key);
  if (!node)
    return false;
  std::vector<Fragment> fragments = readFragments(*node, label, builder);

  result = AttributedText();
  bool several = false;
  if (label && !unifyParagraphs(fragments, several)) {
    document::Reader(*node, builder.getPass().problems)
        .refuseElement("has paragraph styles that are not supported");
  }
  std::string text;
  std::vector<resources::Object *> styles;
  std::map<resources::Object *, size_t> indices; // into styles
  std::vector<Run> runs;
  Shared shared;
  for (const Fragment &fragment : fragments) {
    // A label takes its font from the attributes; without one in them, what
    // Apple's ibtool writes was not measured.
    if (label && !fragment.style.font)
      document::Reader(*node, builder.getPass().problems)
          .refuseElement("has text without a font, which is not supported");
    resources::Object *attributes =
        makeAttributes(fragment.style, several, label ? lineBreak : -1,
                       shared, builder);
    const auto found = indices.emplace(attributes, styles.size());
    if (found.second)
      styles.push_back(attributes);
    const size_t index = found.first->second;
    const size_t units = countUnits(fragment.text);
    if (!runs.empty() && runs.back().style == index)
      runs.back().length += units;
    else
      runs.push_back(Run{units, index});
    text += fragment.text;
  }
  if (!fragments.empty()) {
    const Style &first = fragments[0].style;
    result.font = first.font;
    result.color = first.color;
    result.fontSize = first.fontSize;
    // UITextAlignment has the center and the right the other way round.
    const int64_t alignment = first.paragraph.alignment;
    result.alignment = alignment == CENTER  ? 1
                       : alignment == RIGHT ? 2
                                            : alignment;
  }

  resources::Graph &graph = builder.getGraph();
  result.string = makeString(text, builder);
  result.attributed = label ? graph.make("NSMutableAttributedString",
                                         "NSMutableAttributedString")
                            : graph.make("NSAttributedString",
                                         "NSAttributedString");
  result.attributed->setObject(
      "NSString",
      label ? graph.text("NSMutableString", text) : result.string);
  if (styles.size() == 1) {
    result.attributed->setObject("NSAttributes", styles[0]);
  } else if (styles.size() > 1) {
    resources::Object *list = graph.list("NSMutableArray");
    for (resources::Object *style : styles)
      list->append(style);
    util::Bytes info;
    for (const Run &run : runs) {
      shared::appendNumber(info, run.length);
      shared::appendNumber(info, run.style);
    }
    result.attributed->setObject("NSAttributes", list);
    result.attributed->setObject("NSAttributeInfo",
                                 graph.data("NSMutableData", info));
  }
  return true;
}

} // unnamed namespace

bool makeLabelText(document::Reader &reader, int64_t lineBreakMode,
                   nib::Builder &builder, AttributedText &result) {
  return makeText(reader, "attributedText", true, lineBreakMode, builder,
                  result);
}

resources::Object *makeTitleAttributes(resources::Object *font,
                                       nib::Builder &builder) {
  Style style;
  style.font = font;
  Shared shared;
  return makeAttributes(style, false, -1, shared, builder);
}

bool makeButtonTitle(document::Reader &state, nib::Builder &builder,
                     AttributedText &result) {
  return makeText(state, "attributedTitle", false, -1, builder, result);
}

} // namespace uikit
