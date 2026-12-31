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

// Up to this version of Xcode, a text field that says "textColor" has the
// color of the text of controls.
const int64_t LastControlTextVersion = 14200;
const int64_t FirstTextColorVersion = 14300;

// From this macOS on, a text field with a bezel has a list of subviews. Below
// it has one if a constraint is about its baseline.
const target::Version EmptySubviews(15, 0);

std::string readTextColor(document::Reader &reader, nib::Builder &builder) {
  std::string name = readColorName(reader, "textColor", builder);
  const document::Head &head = builder.getPass().head;
  if (name != "textColor" || head.toolsVersion >= FirstTextColorVersion)
    return name;
  if (!head.hasToolsVersion || head.isNewerThan(LastControlTextVersion))
    reader.refuseElement("with this color and version of Xcode is not "
                         "supported");
  return "controlTextColor";
}

// Whether the editor has set the character picker, which versions of Xcode
// around 9 did on their own.
bool hasCharacterPicker(document::Reader &reader, nib::Builder &builder) {
  if (reader.flag("allowsCharacterPickerTouchBarItem", false))
    return true;
  const document::Head &head = builder.getPass().head;
  const int64_t tools = head.toolsVersion;
  // Where the two ranges begin and end is only known to these versions.
  if (!head.hasToolsVersion || (head.isNewerThan(11700) && tools < 11761) ||
      (head.isNewerThan(12100) && tools < 12117))
    reader.refuseElement("of this version of Xcode is not supported");
  return tools >= 11761 && tools <= 12100;
}

} // unnamed namespace

void fillTextField(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  const CellLook *cell =
      compileCell(reader, object, "textFieldCell", builder);
  if (!cell)
    return;
  const ViewClass view = {
      0, 250, 750,
      cell->emptySubviews &&
          (builder.getPass().target.deployment >= EmptySubviews ||
           builder.isAligned(reader.getNode()))};
  fillControlKeys(reader, object, *cell, view, builder);
  // Of the field, but its cell has the key.
  if (!reader.flag("textCompletion", true)) {
    const document::Node *node = reader.child("textFieldCell", "cell");
    if (resources::Object *own = builder.findObject(*node))
      own->setBoolean("NSAutomaticTextCompletionDisabled", true);
  }
  if (const double width = reader.number("preferredMaxLayoutWidth", 0))
    object.setNumber("NSPreferredMaxLayoutWidth", width);
  object.setInteger("NSTextFieldAlignmentRectInsetsVersion", 2);
  object.setBoolean("NSAllowsWritingTools", true);
  object.setBoolean("NSTextFieldAllowsWritingToolsAffordance", false);
  object.setBoolean("NS.resolvesNaturalAlignmentWithBaseWritingDirection",
                    false);
}

void fillTextFieldCell(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  Flags flags(CellAlways), flags2;
  CellLook &look = readCell(reader, builder);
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
  flags.set(Selectable | SelectableText, editable || selectable);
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
  if (reader.flag("drawsBackground", false))
    object.setBoolean("NSDrawsBackground", true);
  const document::Choice bezels[] = {{"round", 1}, {nullptr, 0}};
  if (reader.has("bezelStyle"))
    object.setInteger("NSTextBezelStyle",
                      reader.choice("bezelStyle", bezels, 0));

  const std::string background =
      readColorName(reader, "backgroundColor", builder);
  const std::string text = readTextColor(reader, builder);
  if (background.empty() || text.empty()) {
    reader.refuseElement("without its two colors is not supported");
  } else {
    object.setObject("NSBackgroundColor",
                     makeSystemColor(reader, background, builder));
    object.setObject("NSTextColor",
                     makeSystemColor(reader, text, builder));
  }
  if (hasCharacterPicker(reader, builder))
    object.setBoolean("NSCharacterPickerEnabled", true);
}

} // namespace appkit
