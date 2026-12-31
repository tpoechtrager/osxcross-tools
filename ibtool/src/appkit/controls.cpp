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

// NSControl and NSCell.

#include "appkit/controls.h"

#include <string>

namespace appkit {

namespace {

// Bits of NSCellFlags2.
const uint32_t NoCellFocusRing = 0x8000;
const uint32_t SmallSize = 0x20000;
const uint32_t MiniSize = 0x40000;
const uint32_t RefusesFirstResponder = 0x2000000;
// Of NSCellFlags: a line that is cut off.
const uint32_t LineIsCut = 0x40;

struct Field {
  int64_t control; // the value of the control
  uint32_t bits;   // of NSCellFlags2
};

// In the order of NSTextAlignment, left first.
const Field Alignments[] = {{0, 0},          {2, 0x4000000}, {1, 0x8000000},
                            {3, 0xC000000},  {4, 0x10000000}};
const document::Choice AlignmentNames[] = {
    {"left", 0},    {"right", 1}, {"center", 2}, {"justified", 3},
    {"natural", 4}, {nullptr, 0}};

// In the order of NSLineBreakMode.
const Field LineBreakModes[] = {{0, 0},     {1, 0x200}, {2, 0x400},
                                {3, 0x600}, {4, 0x800}, {5, 0xA00}};
const document::Choice LineBreakNames[] = {
    {"wordWrapping", 0},     {"charWrapping", 1},   {"clipping", 2},
    {"truncatingHead", 3},   {"truncatingTail", 4}, {"truncatingMiddle", 5},
    {nullptr, 0}};

} // unnamed namespace

CellValues readCellValues(document::Reader &cell, int attributes) {
  CellValues values;
  values.alignment =
      Alignments[cell.choice("alignment", AlignmentNames, 4)].control;
  values.lineBreakMode =
      attributes & LineBreakMode
          ? cell.choice("lineBreakMode", LineBreakNames, 0)
          : 0;
  const document::Choice sizes[] = {
      {"regular", 0}, {"small", 1}, {"mini", 2}, {"large", 3}, {nullptr, 0}};
  const int64_t size = cell.choice("controlSize", sizes, 0);
  values.large = size == 3;
  values.size = values.large ? 0 : size;
  values.continuous = cell.flag("continuous", false);
  values.enabled = cell.flag("enabled", true);
  values.refusesFirstResponder = cell.flag("refusesFirstResponder", false);
  values.singleLine = attributes & SingleLineMode &&
                      cell.flag("usesSingleLineMode", false);
  return values;
}

void setCellBits(const CellValues &values, Flags &flags, Flags &flags2) {
  for (const Field &field : Alignments)
    if (field.control == values.alignment)
      flags2.set(field.bits);
  flags2.set(LineBreakModes[values.lineBreakMode].bits);
  // Clipping and the three kinds of truncating.
  flags.set(LineIsCut, values.lineBreakMode >= 2);
  flags2.set(SmallSize, values.size == 1);
  flags2.set(MiniSize, values.size == 2);
  flags.set(CellContinuous, values.continuous);
  flags.set(CellDisabled, !values.enabled);
  flags2.set(RefusesFirstResponder, values.refusesFirstResponder);
}

void readCellFlags(document::Reader &cell, Flags &flags, Flags &flags2,
                   bool withState) {
  if (withState) {
    const document::Choice states[] = {{"off", 0}, {"on", 1}, {nullptr, 0}};
    flags.set(CellStateOn, cell.choice("state", states, 0) != 0);
  }
  const document::Choice rings[] = {{"none", 1}, {nullptr, 0}};
  flags2.set(NoCellFocusRing, cell.choice("focusRingType", rings, 0) != 0);
}

CellLook &readCell(document::Reader &cell, nib::Builder &builder,
                   int attributes) {
  CellLook *look = new CellLook;
  builder.setNote(cell.getNode(), std::unique_ptr<nib::Note>(look));
  look->values = readCellValues(cell, attributes);
  if (look->values.large && !(attributes & LargeSize))
    cell.refuse("controlSize");
  return *look;
}

void setLargeSize(resources::Object &object, const CellValues &values) {
  if (!values.large)
    return;
  object.setInteger("NSControlSize2", 3);
  object.setBoolean("NSControlSizeExtraLarge", false);
}

Control fillControl(document::Reader &reader, resources::Object &object,
                    const char *element,
                    const std::function<ViewClass(const CellLook &)> &view,
                    nib::Builder &builder) {
  Control control = {nullptr, nullptr};
  const document::Node *node = reader.child(element, "cell");
  if (!node) {
    reader.refuseElement("without its cell is not supported");
    return control;
  }
  builder.setParent(*node, &object);
  resources::Object *cell = builder.compile(*node);
  object.setObject("NSCell", cell);
  // Without an id it was not filled, which is a problem already.
  control.look = static_cast<const CellLook *>(builder.findNote(*node));
  if (control.look) {
    control.cell = cell;
    fillControlKeys(reader, object, *control.look, view(*control.look),
                    builder);
  }
  return control;
}

void fillIdentifier(document::Reader &reader, const Control &control,
                    nib::Builder &builder) {
  if (!reader.has("identifier"))
    return;
  resources::Object *identifier = builder.getGraph().text(
      "NSString", reader.text("identifier", ""));
  control.cell->setObject("NSCellIdentifier", identifier);
}

void fillControlKeys(document::Reader &reader, resources::Object &object,
                     const CellLook &cell, const ViewClass &view,
                     nib::Builder &builder) {
  fillViewKeys(reader, object, view, builder);
  // Of a control, it has no effect.
  const document::Choice rings[] = {{"none", 1}, {nullptr, 0}};
  reader.choice("focusRingType", rings, 0);
  if (reader.flag("allowsExpansionToolTips", false))
    object.setBoolean("NSControlAllowsExpansionToolTips", true);

  const CellValues &values = cell.values;
  // Like Apple's ibtool, only a tag other than 0.
  if (const int64_t tag = reader.integer("tag", 0))
    object.setInteger("NSTag", tag);
  // Apple's ibtool has it so even if the cell is disabled.
  object.setBoolean("NSEnabled", true);
  // In a document of Base.lproj, the control can be mirrored.
  object.setBoolean("NSAllowsLogicalLayoutDirection",
                    builder.getPass().target.localized);
  object.setInteger("NSControlSize", values.size);
  setLargeSize(object, values);
  object.setBoolean("NSControlContinuous", values.continuous);
  object.setBoolean("NSControlRefusesFirstResponder",
                    values.refusesFirstResponder);
  object.setBoolean("NSControlUsesSingleLineMode", values.singleLine);
  object.setInteger("NSControlTextAlignment", values.alignment);
  object.setInteger("NSControlLineBreakMode", values.lineBreakMode);
  object.setInteger("NSControlWritingDirection", cell.writingDirection);
  object.setInteger("NSControlSendActionMask",
                    values.continuous ? cell.actionMask
                                      : cell.idleMask);
}

} // namespace appkit
