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

// NSPopUpButton and NSPopUpButtonCell.

#include "appkit/elements.h"

#include <string>

#include "appkit/controls.h"
#include "appkit/fonts.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// Bits of NSCellFlags.
const uint32_t Bezel = 0x400000;
// Bits of NSButtonFlags.
const uint32_t PushIn = 0x80000000;
const uint32_t LightByBackground = 0x4000000;
const uint32_t LightByGray = 0x2000000;
const uint32_t HasBorder = 0x800000;
const uint32_t Inset2 = 0x4000;
// Bits of NSButtonFlags2.
const uint32_t RoundedBezel = 0x1;
const uint32_t ScalesDown = 0x80;

uint32_t readBehavior(document::Reader &cell, nib::Builder &builder) {
  const document::Node *node = cell.child("behavior", "behavior");
  if (!node)
    return 0;
  document::Reader behavior(*node, builder.getPass().problems);
  uint32_t result = 0;
  if (behavior.yes("pushIn"))
    result |= PushIn;
  if (behavior.yes("lightByBackground"))
    result |= LightByBackground;
  if (behavior.yes("lightByGray"))
    result |= LightByGray;
  return result;
}

// Compiles the menu, whose items choose themselves, and returns the chosen
// item, which the cell shows.
resources::Object *fillChoices(document::Reader &reader,
                               resources::Object &cell,
                               std::string &title, nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  const document::Node *menu = reader.child("menu", "menu");
  const document::Node *selected = reader.reference("selectedItem");
  if (!menu || !selected) {
    reader.refuseElement("without a menu and a selected item is not "
                         "supported");
    return nullptr;
  }
  builder.setParent(*menu, &cell);
  resources::Object *object = builder.compile(*menu);
  cell.setObject("NSMenu", object);

  resources::Graph &graph = builder.getGraph();
  resources::Object *chosen = nullptr;
  for (const document::Node *list : menu->getChildren()) {
    if (list->getName() != "items")
      continue;
    for (const document::Node *node : list->getChildren()) {
      resources::Object *item = builder.findObject(*node);
      if (!item)
        continue;
      document::Reader entry(*node, problems);
      // What the cell does to such items is not measured.
      if (entry.child("menu", "submenu")) {
        entry.refuseElement("of a pop-up button cannot have a submenu");
        continue;
      }
      if (const document::Node *connections =
              entry.child("connections", ""))
        for (const document::Node *connection : connections->getChildren())
          if (connection->getName() == "action")
            entry.refuseElement("of a pop-up button cannot have an action");
      item->setObject("NSAction",
                      graph.text("NSString", "_popUpItemAction:"));
      item->setObject("NSTarget", &cell);
      if (node != selected) {
        if (entry.has("state"))
          entry.refuse("state");
        continue;
      }
      chosen = item;
      // The selected item is on, whether it says so or not.
      if (entry.has("state"))
        entry.expect("state", "on");
      item->setInteger("NSState", 1);
      title = readItemTitle(entry);
    }
  }
  if (!chosen)
    reader.refuseElement("whose selected item is not in its menu is not "
                         "supported");
  return chosen;
}

} // unnamed namespace

void fillPopUpButton(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder) {
  const CellLook *cell =
      compileCell(reader, object, "popUpButtonCell", builder);
  if (!cell)
    return;
  const ViewClass view = {0, 250, cell->hugging, true};
  fillControlKeys(reader, object, *cell, view, builder);
  object.setObject("IBNSShadowedSymbolConfiguration", nullptr);
}

void fillPopUpButtonCell(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  Flags flags(CellAlways), flags2, buttonFlags, buttonFlags2;
  CellLook &look = readCell(reader, builder);
  const CellValues &values = look.values;
  if (values.singleLine)
    reader.refuse("usesSingleLineMode");
  setCellBits(values, flags, flags2);
  readCellFlags(reader, flags, flags2);
  // A cell with a selected item is on; "state" adds nothing to that.
  flags.set(CellStateOn);

  reader.expect("type", "push");
  // The priorities of a pop-up button of another look are not measured.
  reader.expect("bezelStyle", "rounded");
  buttonFlags2.set(RoundedBezel);
  const document::Choice borders[] = {
      {"border", 1}, {"bezel", 2}, {"borderAndBezel", 3}, {nullptr, 0}};
  const int64_t border = reader.choice("borderStyle", borders, 0);
  buttonFlags.set(HasBorder, border & 1);
  flags.set(Bezel, border & 2);
  look.hugging = border & 1 ? 750 : 250;
  const document::Choice insets[] = {{"0", 0}, {"2", 1}, {nullptr, 0}};
  buttonFlags.set(Inset2, reader.choice("inset", insets, 0) != 0);
  const document::Choice scalings[] = {
      {"proportionallyDown", ScalesDown}, {nullptr, 0}};
  buttonFlags2.set(
      static_cast<uint32_t>(reader.choice("imageScaling", scalings, 0)));

  const uint32_t behavior = readBehavior(reader, builder);
  buttonFlags.set(behavior);
  const uint32_t light = LightByBackground | LightByGray;
  if (behavior != light && behavior != (light | PushIn))
    reader.refuseElement("with this behavior is not supported");
  object.setInteger("NSCellFlags", flags.value());
  object.setInteger("NSCellFlags2", flags2.value());
  object.setInteger("NSButtonFlags", buttonFlags.value());
  object.setInteger("NSButtonFlags2", buttonFlags2.value());
  object.setInteger("NSBezelStyle", 1);
  object.setInteger("NSAuxButtonType", behavior & PushIn ? 7 : 0);

  // The title of the cell is replaced by that of the selected item.
  reader.text("title", "");
  std::string title;
  object.setObject("NSMenuItem",
                   fillChoices(reader, object, title, builder));
  object.setObject("NSContents", graph.text("NSString", title));
  object.setObject("NSSupport",
                   readFont(reader, PopUpFontFlags, builder));
  object.setObject("NSControlView", builder.getParent(reader.getNode()));
  object.setObject("NSAlternateContents", graph.text("NSString", ""));
  object.setObject("NSKeyEquivalent", graph.text("NSString", ""));
  object.setInteger("NSPeriodicDelay", 400);
  object.setInteger("NSPeriodicInterval", 75);
  object.setBoolean("NSMenuItemRespectAlignment", true);
  const document::Choice edges[] = {{"maxY", 3}, {nullptr, 0}};
  object.setInteger("NSPreferredEdge",
                    reader.choice("preferredEdge", edges, 1));
  object.setBoolean("NSUsesItemFromMenu", true);
  object.setBoolean("NSAltersState", true);
  const document::Choice arrows[] = {
      {"arrowAtCenter", 1}, {"noArrow", 0}, {nullptr, 0}};
  if (const int64_t arrow = reader.choice("arrowPosition", arrows, 2))
    object.setInteger("NSArrowPosition", arrow);
}

} // namespace appkit
