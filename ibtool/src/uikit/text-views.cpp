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

#include "uikit/text-views.h"

#include <string>

#include "nib/localized-text.h"
#include "uikit/colors.h"
#include "uikit/fonts.h"
#include "uikit/scroll-views.h"
#include "uikit/text-input.h"
#include "uikit/views.h"
#include "uikit/visual-effects.h"

namespace uikit {

namespace {

const document::Choice LayoutManagers[] = {
    {"textKit1", 1}, {"textKit2", 2}, {nullptr, 0}};

const struct {
  const char *attribute;
  int64_t bit;
} Detectors[] = {{"phoneNumber", 1},     {"link", 2},
                 {"address", 4},         {"calendarEvent", 8},
                 {"shipmentTrackingNumber", 16},
                 {"flightNumber", 32},   {"lookupSuggestion", 64}};

// CoreFoundation keeps such a string in the pointer, so that equal ones are
// one object: up to 7 characters of ASCII, or up to 9 or 11 of the more
// frequent ones. Apple's ibtool then has the localizable text in the
// attributed string, and the plain text otherwise. All text views with such a
// text have one localizable string, the one with the key of the first.
bool isShortString(const std::string &text) {
  const std::string frequent = "eilotrm.apdnsIc ufkMShjTRxgC4013"
                               "bDNvwyUL2O856P-B79AFKEWV_zGJ/HYX";
  for (const char c : text)
    if (static_cast<unsigned char>(c) >= 128)
      return false;
  if (text.size() <= 7)
    return true;
  const size_t letters = text.size() <= 9 ? frequent.size() : 32;
  return text.size() <= 11 &&
         text.find_first_not_of(frequent.substr(0, letters)) ==
             std::string::npos;
}

// The class that Apple's ibtool gives the string of a text of more than 512
// characters, which is mutable then. The string of the attributed text is one
// of its own there, also where the text is not localized. Outside of the basic
// plane this was not understood, so that longer texts are refused.
const char *getStringClass(document::Reader &reader, const std::string &text) {
  size_t units = 0;
  bool basic = true;
  for (const char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);
    if ((byte & 0xc0) != 0x80)
      units += byte >= 0xf0 ? 2 : 1;
    basic &= byte < 0xf0;
  }
  if (!basic && units > 256)
    reader.refuseElement("with a long text with characters outside of the "
                         "basic plane is not supported");
  return units > 512 ? "NSMutableString" : "NSString";
}

// The attributes of the text: one dictionary for each combination of them.
resources::Object *makeAttributes(resources::Object *color,
                                  resources::Object *font, int64_t alignment,
                                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *&attributes = builder.getNamed(
      "textAttributes " +
      std::to_string(reinterpret_cast<uintptr_t>(color)) + " " +
      std::to_string(reinterpret_cast<uintptr_t>(font)) + " " +
      std::to_string(alignment));
  if (attributes)
    return attributes;
  attributes = graph.dictionary("NSDictionary");
  if (color)
    attributes->append(graph.text("NSString", "NSColor"), color);
  attributes->append(graph.text("NSString", "NSFont"), font);
  resources::Object *style =
      graph.make("NSMutableParagraphStyle", "NSMutableParagraphStyle");
  // NSTextAlignment counts center and right the other way round.
  const int64_t paragraph = alignment == 1 ? 2 : alignment == 2 ? 1 : alignment;
  if (paragraph)
    style->setInteger("NSAlignment", paragraph);
  style->setObject("NSTabStops", nullptr);
  attributes->append(graph.text("NSString", "NSParagraphStyle"), style);
  return attributes;
}

void setText(document::Reader &reader, resources::Object &view,
             resources::Object *color, resources::Object *font,
             int64_t alignment, nib::Builder &builder) {
  if (!reader.has("text") && !reader.child("string", "text"))
    return;
  const std::string text = reader.string("text", "");
  if (text.empty())
    return;
  resources::Graph &graph = builder.getGraph();
  const char *stringClass = getStringClass(reader, text);
  resources::Object *plain = nullptr, *attributedText = nullptr;
  // Apple's ibtool does not localize the text of a text view with a custom
  // class.
  if (builder.getPass().target.localized && !reader.has("customClass")) {
    const bool isShort = isShortString(text);
    resources::Object *unshared = nullptr;
    resources::Object *&localized =
        isShort ? builder.getNamed("textViewText " + text) : unshared;
    if (!localized)
      localized =
          nib::makeLocalizedText(builder, reader.getNode(), "text", text);
    plain = localized;
    attributedText = isShort ? localized : graph.text(stringClass, text);
  } else {
    plain = graph.text(stringClass, text);
    attributedText = graph.text(stringClass, text);
  }
  view.setObject("UIText", plain);
  resources::Object *attributed =
      graph.make("NSAttributedString", "NSAttributedString");
  attributed->setObject("NSString", attributedText);
  attributed->setObject("NSAttributes",
                        makeAttributes(color, font, alignment, builder));
  view.setObject("UIAttributedText", attributed);
}

// The view whose subview 'node' is. A view in another place, such as the header
// of a table view, takes no tint color from it.
const document::Node *getSuperview(const document::Node &node) {
  const document::Node *list = node.getParent();
  return list && list->getName() == "subviews" ? list->getParent() : nullptr;
}

const document::Node *findTintColor(const document::Node &view,
                                  const nib::Pass &pass) {
  for (const document::Node *child : view.getChildren())
    if (child->getName() == "color" && child->getKey() == "tintColor")
      return isInheritedTint(*child) ? nullptr : child;
  const document::Node *node = getRootTint(view, pass);
  return node && !isInheritedTint(*node) ? node : nullptr;
}

// What a link in the text looks like when it is pressed. Its color is the tint
// color of the view, or without one that of its superview. Apple's ibtool does
// not look at the views around that.
void setHighlight(document::Reader &reader, resources::Object &view,
                  nib::Builder &builder) {
  resources::Object *color = nullptr;
  const document::Node *node = reader.child("color", "tintColor");
  const document::Node *superview = getSuperview(reader.getNode());
  if (node && isInheritedTint(*node))
    node = nullptr;
  if (!node && superview) {
    if (isEffectContent(*superview))
      color = getEffectTint(*superview, builder);
    if (!color)
      node = findTintColor(*superview, builder.getPass());
  }
  if (node)
    color = makeForegroundColor(*node, builder);
  else if (!color)
    color = makeSystemColor("systemBlueColor", builder);
  if (!color)
    return;
  resources::Graph &graph = builder.getGraph();
  resources::Object *highlight = graph.dictionary("NSDictionary");
  highlight->append(graph.text("NSString", "NSColor"), color);
  highlight->append(graph.text("NSString", "NSTextHighlightOutlineColor"),
                    makeSystemColor("secondarySystemFillColor", builder));
  view.setObject("UITextHighlightAttributes", highlight);
}

void setDataDetectors(document::Reader &reader, resources::Object &view,
                      nib::Builder &builder) {
  const document::Node *node =
      reader.child("dataDetectorType", "dataDetectorTypes");
  if (!node)
    return;
  document::Reader types(*node, builder.getPass().problems);
  int64_t mask = 0;
  for (const auto &detector : Detectors)
    if (types.yes(detector.attribute))
      mask |= detector.bit;
  if (mask)
    view.setInteger("UIDataDetectorTypes", mask);
}

} // unnamed namespace

void fillTextView(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder) {
  Usual usual;
  // A text view that does not scroll does not say that it clips.
  usual.clips = reader.flag("scrollEnabled", true);
  usual.background = Background::TEXT_VIEW;
  if (!reader.requireID() ||
      !setViewValues(reader, object, builder, usual))
    return;
  setScrolling(reader, object);

  resources::Object *color = nullptr;
  if (const document::Node *node = reader.child("color", "textColor"))
    color = makeForegroundColor(*node, builder);
  else if (const document::Node *none = reader.child("nil", "textColor"))
    document::Reader(*none, builder.getPass().problems);
  const Font font = makeFont(reader, "fontDescription", 17, builder);
  const int64_t alignment = readTextAlignment(reader);
  if (font.object)
    setText(reader, object, color, font.object, alignment, builder);
  if (reader.yes("adjustsFontForContentSizeCategory"))
    object.setBoolean("UIAdjustsFontForContentSizeCategory", true);
  object.setObject("UIFont", font.object);
  if (color)
    object.setObject("UITextColor", color);
  object.setInteger("UITextAlignment", alignment);
  if (!reader.flag("editable", true))
    object.setBoolean("UIEditable", false);
  setDataDetectors(reader, object, builder);
  if (!reader.flag("selectable", true))
    object.setBoolean("UISelectable", false);
  setTextInputTraits(reader, object, /*usual=*/2, /*takesSecure=*/false,
                     builder); // sentences
  if (reader.has("layoutManager"))
    object.setInteger("UITextViewTextKitCodingFlavor",
                      reader.choice("layoutManager", LayoutManagers, 0));
  setHighlight(reader, object, builder);
  object.setBoolean("UITextAllowsNumberPadPopover", true);
  setOwnConstraints(reader.getNode(), object, builder);
}

} // namespace uikit
