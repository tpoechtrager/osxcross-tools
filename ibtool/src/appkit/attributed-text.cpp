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

#include "appkit/attributed-text.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "appkit/colors.h"
#include "appkit/fonts.h"

namespace appkit {

namespace {

// The attributes of a fragment. Colors and fonts are one object each for equal
// ones, so equal fragments compare equal.
struct Style {
  resources::Object *color, *font, *original;
  bool paragraph;
  int64_t alignment;
  bool tightening; // the factor is not 0

  bool operator==(const Style &other) const {
    return color == other.color && font == other.font &&
           original == other.original && paragraph == other.paragraph &&
           alignment == other.alignment && tightening == other.tightening;
  }
};

struct Run {
  size_t length, style; // UTF-16 units and the index of the dictionary
};

// Apple's ibtool gives a character that the font of its fragment does not have
// another font. These are measured to be in all fonts that are accepted. The
// length in UTF-16 units is added to 'units'.
bool readCharacters(const std::string &text, size_t &units) {
  for (size_t i = 0; i < text.size(); ++i) {
    const unsigned char c = text[i];
    if (c == '\n' || (c >= 0x20 && c < 0x7f)) {
      ++units;
      continue;
    }
    // U+2013, 2014, 2018, 2019, 201C, 201D and 2026.
    if (c != 0xe2 || i + 2 >= text.size() ||
        static_cast<unsigned char>(text[i + 1]) != 0x80)
      return false;
    const unsigned char last = text[i + 2];
    if (last != 0x93 && last != 0x94 && last != 0x98 && last != 0x99 &&
        last != 0x9c && last != 0x9d && last != 0xa6)
      return false;
    i += 2;
    ++units;
  }
  return true;
}

resources::Object *readNamedColor(document::Reader &reader,
                                  nib::Builder &builder) {
  // Whether two other colors are one dictionary or two was not measured.
  const document::Node *node =
      document::findChild(reader.getNode(), "color", "NSColor");
  if (node) {
    const std::string *space = document::findValue(*node, "colorSpace");
    if (!space || *space != "catalog")
      reader.refuseElement("with a color that is not a named one is not "
                           "supported");
  }
  return readColor(reader, "NSColor", builder);
}

// The measured fonts: a named one of size 12 and the semibold system font of
// size 13. Apple's ibtool gives other system fonts the flags of another one.
resources::Object *readTextFont(document::Reader &attributes, const char *key,
                                nib::Builder &builder) {
  const document::Node *node =
      document::findChild(attributes.getNode(), "font", key);
  if (!node)
    return nullptr;
  const std::string *metaFont = document::findValue(*node, "metaFont");
  const std::string *size = document::findValue(*node, "size");
  const bool measured =
      !document::findValue(*node, "textStyle") && size &&
      (metaFont ? *metaFont == "systemSemibold" && *size == "13"
                : *size == "12");
  if (!measured)
    attributes.refuseElement("with a font that was not measured is not "
                             "supported");
  return readFont(attributes, 0, builder, nullptr, key);
}

Style readStyle(document::Reader &fragment, nib::Builder &builder) {
  Style style = {nullptr, nullptr, nullptr, false, 4, false};
  const document::Node *node = fragment.child("attributes", "");
  if (node) {
    document::Reader attributes(*node, builder.getPass().problems);
    style.color = readNamedColor(attributes, builder);
    style.font = readTextFont(attributes, "NSFont", builder);
    style.original = readTextFont(attributes, "NSOriginalFont", builder);
    const document::Node *paragraph =
        attributes.child("paragraphStyle", "NSParagraphStyle");
    if (paragraph) {
      document::Reader values(*paragraph, builder.getPass().problems);
      const document::Choice alignments[] = {{"left", 0},      {"right", 1},
                                             {"center", 2},    {"justified", 3},
                                             {"natural", 4},   {nullptr, 0}};
      style.paragraph = true;
      style.alignment = values.choice("alignment", alignments, 4);
      // Other values give keys that are not measured.
      if (values.has("lineBreakMode"))
        values.expect("lineBreakMode", "wordWrapping");
      if (values.has("baseWritingDirection"))
        values.expect("baseWritingDirection", "natural");
      style.tightening = !values.has("tighteningFactorForTruncation");
      if (!style.tightening &&
          values.number("tighteningFactorForTruncation", 0) != 0)
        values.refuse("tighteningFactorForTruncation");
    }
  }
  // The font of text without one.
  if (!style.font)
    style.font = makeSystemFont("Helvetica", 12, 16, builder);
  return style;
}

resources::Object *makeAttributes(const Style &style, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *attributes = graph.dictionary("NSDictionary");
  const auto add = [&](const char *name, resources::Object *value) {
    if (value)
      attributes->append(graph.text("NSString", name), value);
  };
  add("NSColor", style.color);
  add("NSFont", style.font);
  add("NSOriginalFont", style.original);
  if (style.paragraph) {
    resources::Object *paragraph =
        graph.make("NSParagraphStyle", "NSParagraphStyle");
    if (style.alignment != 0)
      paragraph->setInteger("NSAlignment", style.alignment);
    // Without a factor in the document, that of 0.05 as a float.
    if (style.tightening)
      paragraph->setNumber("NSTighteningFactorForTruncation",
                           static_cast<double>(0.05f));
    paragraph->setObject("NSTabStops", nullptr);
    paragraph->setInteger("NSAllowsTighteningForTruncation", 1);
    add("NSParagraphStyle", paragraph);
  }
  return attributes;
}

// The line height of Helvetica 12, measured with 1 to 40 lines.
const double LineHeight = 14;

// The space at both ends of a line, NSTextContainer's lineFragmentPadding.
const double LinePadding = 5;

// No character of the class is wider in Helvetica of size 12. The widest of
// each class, of all accepted characters, by CTFontGetAdvancesForGlyphs() on
// macOS 26, in em: space 0.278, "@" 1.015, "M" and "m" 0.833, capitals and "w"
// 0.778, "&" 0.667, the others 0.584.
double widthBound(unsigned char c) {
  double em = 0.6;
  if (c == ' ')
    em = 0.28;
  else if (c == '@' || c == 'W' || c == '%' || c >= 0x80)
    em = 1.02;
  else if (c == 'M' || c == 'm')
    em = 0.84;
  else if ((c >= 'A' && c <= 'Z') || c == 'w' || c == '&')
    em = 0.79;
  return em * 12;
}

// Seven bits of a number in each byte, the lowest first.
void appendNumber(util::Bytes &bytes, size_t number) {
  for (; number >= 0x80; number >>= 7)
    bytes.push_back(static_cast<uint8_t>(number | 0x80));
  bytes.push_back(static_cast<uint8_t>(number));
}

} // unnamed namespace

StoredText fillTextStorage(document::Reader &textView,
                           resources::Object &storage,
                           nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node *node =
      textView.child("attributedString", "textStorage");
  std::string text;
  std::vector<Style> styles;
  std::vector<Run> runs;
  if (node) {
    document::Reader string(*node, builder.getPass().problems);
    // What Apple's ibtool writes for one there is not measured.
    if (builder.isEmbedded())
      string.refuseElement("in a storyboard or prototype view is not "
                           "supported");
    for (const document::Node *child : node->getChildren()) {
      document::Reader fragment(*child, builder.getPass().problems);
      if (child->getName() != "fragment") {
        fragment.refuseElement("in an attributed string is not supported");
        continue;
      }
      const std::string content = fragment.string("content", "");
      size_t units = 0;
      if (!readCharacters(content, units))
        fragment.refuseElement("with characters that the font may not have is "
                               "not supported");
      const Style style = readStyle(fragment, builder);
      if (content.empty())
        continue;
      // Apple's ibtool gives a whole paragraph one style.
      if (!styles.empty() && (style.paragraph != styles[0].paragraph ||
                              style.alignment != styles[0].alignment ||
                              style.tightening != styles[0].tightening))
        fragment.refuseElement("with another paragraph style than the one "
                               "before it is not supported");
      const size_t index =
          std::find(styles.begin(), styles.end(), style) - styles.begin();
      if (index == styles.size())
        styles.push_back(style);
      if (!runs.empty() && runs.back().style == index)
        runs.back().length += units;
      else
        runs.push_back(Run{units, index});
      text += content;
    }
    if (node->getChildren().empty())
      string.refuseElement("without a fragment is not supported");
  }

  storage.setObject("NSString", graph.text("NSMutableString", text));
  if (styles.size() == 1) {
    storage.setObject("NSAttributes", makeAttributes(styles[0], builder));
  } else if (styles.size() > 1) {
    resources::Object *list = graph.list("NSMutableArray");
    for (const Style &style : styles)
      list->append(makeAttributes(style, builder));
    util::Bytes info;
    for (const Run &run : runs) {
      appendNumber(info, run.length);
      appendNumber(info, run.style);
    }
    storage.setObject("NSAttributes", list);
    storage.setObject("NSAttributeInfo", graph.data("NSMutableData", info));
  }
  StoredText stored = {text, true};
  for (const Style &style : styles)
    stored.helvetica =
        stored.helvetica &&
        style.font == makeSystemFont("Helvetica", 12, 16, builder);
  return stored;
}

// Lines are counted as if they only broke at spaces and as if the characters
// were as wide as their bounds: neither gives fewer lines than the text has.
// A text with a word that may be longer than a line does not surely fit, as
// it also breaks after characters such as "-", "/" and "?" in it, which leaves
// lines shorter (measured with macOS 26).
bool surelyFits(const StoredText &stored, double width, double height) {
  const double room = width - 2 * LinePadding;
  if (!stored.helvetica)
    return false;
  size_t lines = 1;
  double used = 0, word = 0;
  bool longWord = false;
  const auto place = [&] {
    if (used > 0 && used + word > room) {
      ++lines;
      used = 0;
    }
    used += word;
    longWord = longWord || word > room;
    word = 0;
  };
  for (const char c : stored.text) {
    const unsigned char byte = c;
    if (byte >= 0x80 && byte < 0xc0) // of a character that was counted
      continue;
    if (c == '\n') {
      place();
      ++lines;
      used = 0;
    } else if (c == ' ') {
      place();
      used += widthBound(byte);
    } else {
      word += widthBound(byte);
    }
  }
  place();
  return !longWord && lines * LineHeight <= height;
}

} // namespace appkit
