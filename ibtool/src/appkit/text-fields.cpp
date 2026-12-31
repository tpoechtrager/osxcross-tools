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

// NSTextField and NSTextFieldCell.

#include "appkit/elements.h"

#include <string>

#include "appkit/colors.h"
#include "appkit/controls.h"
#include "appkit/fonts.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// Bits of NSCellFlags.
const uint32_t Selectable = 0x1;
const uint32_t Scrollable = 0x100000;
const uint32_t SelectableText = 0x200000;
const uint32_t Bezeled = 0x400000;
const uint32_t Bordered = 0x800000;
const uint32_t Editable = 0x10000000;
// Bits of NSCellFlags2.
const uint32_t SingleLine = 0x40;
const uint32_t NoUndo = 0x1000;
const uint32_t ActsOnEndEditing = 0x400000;

// Up to this version of Xcode, an editable text field with a background that
// says "textColor" has the color of the text of controls.
const int64_t LastControlTextVersion = 14200;
const int64_t FirstTextColorVersion = 14300;

// From this macOS on, a text field with a bezel has a list of subviews. Below
// it has one if a constraint is about its baseline.
const target::Version EmptySubviews(15, 0);

// Below this macOS the cell of a round text field does not say that it draws
// its background.
const target::Version RoundDrawsBackground(15, 0);

// From this macOS on, the cell of a field that is editable and not selectable
// has no bit for being selectable.
const target::Version EditableNotSelectable(15, 0);

// Null without the element, for which Apple's ibtool writes no color of the
// background and that of controls for the text.
resources::Object *readTextColor(document::Reader &reader, bool editable,
                                 nib::Builder &builder) {
  const document::Node *node = reader.child("color", "textColor");
  if (!node)
    return makeSystemColor(reader, "controlColor", builder);
  document::Reader color(*node, builder.getPass().problems);
  const document::Head &head = builder.getPass().head;
  const document::Node *background = reader.child("color", "backgroundColor");
  // Only a color of a catalog has a name; a name of another one stays unread
  // and is refused.
  if (!editable || !background || color.text("colorSpace", "") != "catalog" ||
      color.text("name", "") != "textColor" ||
      head.toolsVersion >= FirstTextColorVersion)
    return readColor(reader, "textColor", builder);
  // Measured with this background.
  document::Reader own(*background, builder.getPass().problems);
  if (!head.hasToolsVersion || head.isNewerThan(LastControlTextVersion) ||
      own.text("colorSpace", "") != "catalog" ||
      own.text("name", "") != "textBackgroundColor")
    reader.refuseElement("with this color and version of Xcode is not "
                         "supported");
  color.expect("colorSpace", "catalog");
  color.expect("catalog", "System");
  return makeSystemColor(color, "controlTextColor", builder);
}

// Whether the editor has set the character picker, which versions of Xcode
// around 9 did on their own. The field has the attribute, its cell the key.
bool hasCharacterPicker(document::Reader &field, nib::Builder &builder) {
  const bool has = field.has("allowsCharacterPickerTouchBarItem");
  if (field.flag("allowsCharacterPickerTouchBarItem", false))
    return true;
  if (has)
    field.refuseElement("that turns the character picker off is not supported");
  const document::Head &head = builder.getPass().head;
  const int64_t tools = head.toolsVersion;
  // Where the two ranges begin and end is only known to these versions.
  if (!head.hasToolsVersion || (head.isNewerThan(11700) && tools < 11761) ||
      (head.isNewerThan(12100) && tools < 12117))
    field.refuseElement("of this version of Xcode is not supported");
  return tools >= 11761 && tools <= 12100;
}

// The input sources of a secure field, which Apple's ibtool sets to the Roman
// ones whatever the document lists, and leaves out without bullets.
void fillInputLocales(document::Reader &cell, resources::Object &object,
                      nib::Builder &builder) {
  const char *const roman = "NSAllRomanInputSourcesLocaleIdentifier";
  if (const document::Node *list =
          cell.child("allowedInputSourceLocales", "")) {
    document::Problems &problems = builder.getPass().problems;
    document::Reader locales(*list, problems);
    for (const document::Node *child : list->getChildren()) {
      if (child->getName() != "string")
        continue;
      document::Reader locale(*child, problems);
      if (locale.content() != roman)
        locale.refuseElement("of this input source is not supported");
    }
  }
  if (!cell.flag("echosBullets", true))
    return;
  resources::Graph &graph = builder.getGraph();
  resources::Object *locales = graph.list("NSArray");
  locales->append(graph.text("NSString", roman));
  object.setObject("NSAllowedInputLocales", locales);
}

// A secure text field differs from a text field in a few keys.
void fillField(document::Reader &reader, resources::Object &object,
               bool secure, nib::Builder &builder) {
  const char *const element =
      secure ? "secureTextFieldCell" : "textFieldCell";
  const CellLook *cell = compileCell(reader, object, element, builder);
  if (!cell)
    return;
  const ViewClass view = {
      0, 250, 750,
      cell->emptySubviews &&
          (builder.getPass().target.deployment >= EmptySubviews ||
           builder.isAligned(reader.getNode()))};
  fillControlKeys(reader, object, *cell, view, builder);
  fillIdentifier(reader, object, element, builder);
  // Of the field, but its cell has the keys.
  const bool completes = reader.flag("textCompletion", true);
  const bool picker = hasCharacterPicker(reader, builder);
  const document::Node *node = reader.child(element, "cell");
  if (resources::Object *own = builder.findObject(*node)) {
    if (!completes)
      own->setBoolean("NSAutomaticTextCompletionDisabled", true);
    if (picker)
      own->setBoolean("NSCharacterPickerEnabled", true);
  }
  // Only of a document with constraints.
  const double width = reader.number("preferredMaxLayoutWidth", 0);
  if (width && builder.getPass().head.autolayout)
    object.setNumber("NSPreferredMaxLayoutWidth", width);
  object.setInteger("NSTextFieldAlignmentRectInsetsVersion", 2);
  object.setBoolean("NSAllowsWritingTools", !secure);
  object.setBoolean("NSTextFieldAllowsWritingToolsAffordance", false);
  object.setBoolean("NS.resolvesNaturalAlignmentWithBaseWritingDirection",
                    false);
}

void fillFieldCell(document::Reader &reader, resources::Object &object,
                   bool secure, nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  Flags flags(CellAlways), flags2;
  CellLook &look = readCell(reader, builder, /*largeSize=*/true);
  const CellValues &values = look.values;
  setCellBits(values, flags, flags2);
  readCellFlags(reader, flags, flags2);

  const bool editable = reader.flag("editable", false);
  const bool selectable = reader.flag("selectable", false);
  const bool scrollable = reader.flag("scrollable", false);
  // Which of the truncating modes take the bit away is not known.
  if (scrollable && values.lineBreakMode >= 3)
    reader.refuseElement("that scrolls and truncates is not supported");
  flags.set(Editable, editable);
  flags.set(SelectableText, editable || selectable);
  flags.set(Selectable, selectable || (editable && builder.getPass().target
                                                       .deployment <
                                                   EditableNotSelectable));
  flags.set(Scrollable, scrollable);
  const document::Choice borders[] = {
      {"bezel", Bezeled}, {"border", Bordered}, {nullptr, 0}};
  const int64_t border = reader.choice("borderStyle", borders, 0);
  flags.set(static_cast<uint32_t>(border));
  look.emptySubviews = border == Bezeled;
  flags2.set(SingleLine, values.singleLine);
  flags2.set(NoUndo, !reader.flag("allowsUndo", true));
  flags2.set(ActsOnEndEditing,
             reader.flag("sendsActionOnEndEditing", false));
  object.setInteger("NSCellFlags", flags.value());
  object.setInteger("NSCellFlags2", flags2.value());
  setLargeSize(object, values);

  object.setObject("NSContents",
                   nib::makeLocalizedText(builder, node, "title",
                                          reader.string("title", "")));
  object.setObject("NSSupport", readFont(reader, 0, builder));
  if (reader.has("placeholderString"))
    object.setObject("NSPlaceholderString",
                     nib::makeLocalizedText(
                         builder, node, "placeholderString",
                         reader.text("placeholderString", "")));
  object.setObject("NSControlView", builder.getParent(node));
  const document::Choice bezels[] = {{"round", 1}, {nullptr, 0}};
  const bool round = reader.choice("bezelStyle", bezels, 0) == 1;
  const bool drawsBackground = reader.flag("drawsBackground", false);
  if (drawsBackground &&
      (!round || builder.getPass().target.deployment >= RoundDrawsBackground))
    object.setBoolean("NSDrawsBackground", true);
  if (round)
    object.setInteger("NSTextBezelStyle", 1);

  if (resources::Object *background =
          readColor(reader, "backgroundColor", builder))
    object.setObject("NSBackgroundColor", background);
  if (resources::Object *text = readTextColor(reader, editable, builder))
    object.setObject("NSTextColor", text);
  if (secure)
    fillInputLocales(reader, object, builder);
}

} // unnamed namespace

void fillTextField(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  fillField(reader, object, /*secure=*/false, builder);
}

void fillTextFieldCell(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  fillFieldCell(reader, object, /*secure=*/false, builder);
}

void fillSecureTextField(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder) {
  fillField(reader, object, /*secure=*/true, builder);
}

void fillSecureTextFieldCell(document::Reader &reader,
                             resources::Object &object,
                             nib::Builder &builder) {
  fillFieldCell(reader, object, /*secure=*/true, builder);
}

} // namespace appkit
