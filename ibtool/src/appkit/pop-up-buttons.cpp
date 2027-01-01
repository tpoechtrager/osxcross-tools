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
#include <vector>

#include "appkit/button-cells.h"
#include "appkit/colors.h"
#include "appkit/fonts.h"

namespace appkit {

namespace {

const uint32_t TruncatesLastLine = 0x100; // of NSCellFlags2

struct Choices {
  std::vector<const document::Node *> items; // the <menuItem>s of the menu
  int64_t index = -1;                        // of the selected one
  const document::Node *shown = nullptr;     // by the cell
  bool shownHasState = false;
};

// Reads which item of the menu the button shows and what states its items
// have; the note tells the items.
Choices readChoices(document::Reader &reader, const document::Node &menu,
                    bool pullDown, bool alters, MenuNote &note,
                    nib::Builder &builder) {
  Choices choices;
  const document::Node *selected = reader.reference("selectedItem");
  // A storyboard selects an item on its own without it, in a way that is not
  // known.
  if (!selected && builder.getPass().head.storyboard)
    reader.refuseElement("without a selected item is not supported in "
                         "storyboards of macOS");
  for (const document::Node *list : menu.getChildren()) {
    if (list->getName() != "items")
      continue;
    for (const document::Node *node : list->getChildren())
      if (node->getName() == "menuItem")
        choices.items.push_back(node);
  }
  for (size_t i = 0; i < choices.items.size(); ++i)
    if (choices.items[i] == selected)
      choices.index = static_cast<int64_t>(i);
  if (selected && choices.index < 0)
    reader.refuseElement("whose selected item is not in its menu is not "
                         "supported");
  if (pullDown && !choices.items.empty())
    choices.shown = choices.items[0];
  else if (!pullDown && choices.index >= 0)
    choices.shown = choices.items[choices.index];

  for (const document::Node *node : choices.items) {
    document::Reader entry(*node, builder.getPass().problems);
    const document::Choice states[] = {
        {"off", 0}, {"on", 1}, {"mixed", -1}, {nullptr, 0}};
    MenuNote::Item item{entry.choice("state", states, 0),
                        entry.flag("hidden", false)};
    // Only the selected item of a button that alters the state is on.
    if (!pullDown && alters) {
      if (node == choices.shown)
        item.state = 1;
      else if (item.state == 1)
        item.state = 0;
    }
    if (pullDown && node == choices.shown)
      item.hidden = true;
    if (node == choices.shown)
      choices.shownHasState = item.state != 0;
    note.items[node] = item;
  }
  return choices;
}

// The types and bezel styles that pop-up buttons were measured with. Other
// pairs, such as check boxes, are refused.
bool isMeasuredLook(const std::string &type, const std::string &bezelStyle) {
  const struct {
    const char *type, *bezelStyle;
  } looks[] = {
      {"push", "rounded"},          {"bevel", "regularSquare"},
      {"bevel", "rounded"},         {"square", "shadowlessSquare"},
      {"recessed", "recessed"},     {"smallSquare", "smallSquare"},
      {"roundRect", "roundedRect"}, {"roundTextured", "texturedRounded"},
  };
  for (const auto &look : looks)
    if (type == look.type && bezelStyle == look.bezelStyle)
      return true;
  return false;
}

// Compiles the menu and writes the keys of the cell about it and the choice.
// Returns whether the shown item has a state.
bool fillChoices(document::Reader &reader, resources::Object &cell,
                 const std::string *ownTitle, nib::Builder &builder) {
  const document::Node *menu = reader.child("menu", "menu");
  if (!menu) {
    reader.refuseElement("without a menu is not supported");
    return false;
  }
  const bool pullDown = reader.flag("pullsDown", false);
  const bool alters = reader.flag("altersStateOfSelectedItem", true);
  MenuNote *note = new MenuNote;
  note->popUpCell = &cell;
  builder.setNote(*menu, std::unique_ptr<nib::Note>(note));
  const Choices choices =
      readChoices(reader, *menu, pullDown, alters, *note, builder);
  builder.setParent(*menu, &cell);
  cell.setObject("NSMenu", builder.compile(*menu));

  resources::Object *item = nullptr;
  std::string title;
  if (choices.shown) {
    item = builder.findObject(*choices.shown);
    document::Reader entry(*choices.shown, builder.getPass().problems);
    title = readItemTitle(entry);
  }
  resources::Graph &graph = builder.getGraph();
  cell.setObject("NSMenuItem", item);
  cell.setObject("NSContents",
                 graph.text("NSString", ownTitle ? *ownTitle : title));
  if (choices.index)
    cell.setInteger("NSSelectedIndex", choices.index);
  if (pullDown)
    cell.setBoolean("NSPullDown", true);
  if (alters)
    cell.setBoolean("NSAltersState", true);
  return choices.shownHasState;
}

} // unnamed namespace

void fillPopUpButton(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder) {
  const Control control = fillControl(
      reader, object, "popUpButtonCell",
      [](const CellLook &cell) {
        return ViewClass{0, cell.horizontalHugging, cell.hugging, true};
      },
      builder);
  if (!control.look)
    return;
  fillIdentifier(reader, control, builder);
  object.setObject("IBNSShadowedSymbolConfiguration", nullptr);
  // The cell has the tint color of the button.
  if (resources::Object *color =
          readColor(reader, "contentTintColor", builder))
    control.cell->setObject("NSContentTintColor", color);
}

void fillPopUpButtonCell(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder) {
  Flags flags(CellAlways), flags2;
  CellLook &look = readCell(reader, builder, LineBreakMode);
  // Apple's ibtool does not wrap the title of a pop-up button in a storyboard.
  if (builder.getPass().head.storyboard && look.values.lineBreakMode < 2)
    look.values.lineBreakMode = 2; // clipping
  const CellValues &values = look.values;
  setCellBits(values, flags, flags2);
  // Below macOS 15.0, the cell has the title and the state of the shown item,
  // from then on its own.
  const bool ownValues = builder.getViewTarget() >= target::Version(15, 0);
  readCellFlags(reader, flags, flags2, /*withState=*/false);
  const document::Choice states[] = {
      {"off", 0}, {"on", 1}, {"mixed", 2}, {nullptr, 0}};
  const bool ownState = reader.choice("state", states, 0) != 0;
  flags.set(CellStateOn, ownValues && ownState);
  const std::string ownTitle = reader.string("title", "");
  flags2.set(TruncatesLastLine,
             reader.flag("truncatesLastVisibleLine", false));
  const std::string type = reader.text("type", "");
  checkButtonType(reader, type);
  const std::string bezelStyle = reader.text("bezelStyle", "");
  if (!isMeasuredLook(type, bezelStyle))
    reader.refuse("type");
  const ButtonLook button = readButtonLook(reader, type, look, builder);
  flags.set(CellBezel, button.bezel);
  // Neither has an effect on the NIB.
  reader.integer("tag", 0);
  reader.flag("autoenablesItems", true);

  const bool shownState = fillChoices(
      reader, object, ownValues ? &ownTitle : nullptr, builder);
  if (!ownValues)
    flags.set(CellStateOn, shownState);
  object.setInteger("NSCellFlags", flags.value());
  object.setInteger("NSCellFlags2", flags2.value());
  object.setObject("NSSupport",
                   readFont(reader,
                            type == "recessed" || type == "roundRect"
                                ? 0
                                : PopUpFontFlags,
                            builder));
  object.setObject("NSControlView", builder.getParent(reader.getNode()));
  fillButtonKeys(reader, object, button, nullptr, /*translate=*/false,
                 builder);
  object.setBoolean("NSMenuItemRespectAlignment", true);
  const document::Choice edges[] = {
      {"minX", 0}, {"minY", 1}, {"maxX", 2}, {"maxY", 3}, {nullptr, 0}};
  if (const int64_t edge = reader.choice("preferredEdge", edges, 1))
    object.setInteger("NSPreferredEdge", edge);
  object.setBoolean("NSUsesItemFromMenu", true);
  const document::Choice arrows[] = {{"arrowAtCenter", 1},
                                     {"arrowAtBottom", 2},
                                     {"noArrow", 0},
                                     {nullptr, 0}};
  if (const int64_t arrow = reader.choice("arrowPosition", arrows, 2))
    object.setInteger("NSArrowPosition", arrow);
}

} // namespace appkit
