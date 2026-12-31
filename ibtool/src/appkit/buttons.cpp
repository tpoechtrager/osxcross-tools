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

// NSButton and NSButtonCell.

#include "appkit/elements.h"

#include <string>

#include "appkit/button-cells.h"
#include "appkit/colors.h"
#include "appkit/fonts.h"
#include "appkit/images.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// Bits of NSButtonFlags.
const uint32_t CheckOrRadio = 0x100;
const uint32_t ImageHugsTitle = 0x20;
// Of NSCellFlags2.
const uint32_t MixedState = 0x1000000;
const uint32_t StateIsMixed = 0x800000;
const uint32_t TruncatesLastLine = 0x100;

// The image of the box of a check box or radio button.
resources::Object *makeBoxImage(const char *name, nib::Builder &builder) {
  resources::Object *&image = builder.getNamed(std::string("box:") + name);
  if (image)
    return image;
  resources::Graph &graph = builder.getGraph();
  image = graph.make("NSButtonImageSource", "NSButtonImageSource");
  image->setObject("NSImageName", graph.text("NSString", name));
  return image;
}

// For the cell of a <button> with imageHugsTitle, which is a flag of the cell.
struct HugsTitle : nib::Note {};

} // unnamed namespace

void fillButton(document::Reader &reader, resources::Object &object,
                nib::Builder &builder) {
  if (reader.flag("imageHugsTitle", false))
    builder.setNote(reader.getNode(),
                    std::unique_ptr<nib::Note>(new HugsTitle));
  const CellLook *cell =
      compileCell(reader, object, "buttonCell", builder);
  if (!cell)
    return;
  const ViewClass view = {0, cell->horizontalHugging, cell->hugging, true};
  fillControlKeys(reader, object, *cell, view, builder);
  fillIdentifier(reader, object, "buttonCell", builder);
  object.setObject("IBNSShadowedSymbolConfiguration", nullptr);
  // The cell has the tint color of the button.
  if (resources::Object *color =
          readColor(reader, "contentTintColor", builder))
    if (const document::Node *node = reader.child("buttonCell", "cell"))
      if (resources::Object *own = builder.findObject(*node))
        own->setObject("NSContentTintColor", color);
}

void fillButtonCell(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  Flags flags(CellAlways), flags2;
  CellLook &look = readCell(reader, builder, /*largeSize=*/true);
  const CellValues &values = look.values;
  setCellBits(values, flags, flags2);
  // "mixed" is a state of a button, which is on for the cell.
  const document::Choice states[] = {
      {"off", 0}, {"on", 1}, {"mixed", 2}, {nullptr, 0}};
  const int64_t state = reader.choice("state", states, 0);
  flags.set(CellStateOn, state != 0);
  flags2.set(StateIsMixed, state == 2);
  flags2.set(MixedState, reader.flag("allowsMixedState", false));
  readCellFlags(reader, flags, flags2, /*withState=*/false);
  flags2.set(TruncatesLastLine,
             reader.flag("truncatesLastVisibleLine", false));
  // Has no effect on the NIB.
  reader.yes("showsBorderOnlyWhileMouseInside");
  reader.yes("imageHugsTitle");
  // Apple's ibtool does not give it to the button.
  if (values.singleLine)
    reader.refuse("usesSingleLineMode");

  const std::string type = reader.text("type", "");
  checkButtonType(reader, type);
  // Only radio buttons are measured in a matrix, without a mixed state and
  // the large size.
  const document::Node *around = node.getParent();
  const bool inMatrix = around && (around->getName() == "matrix" ||
                                   around->getName() == "column");
  if (inMatrix) {
    if (type != "radio")
      reader.refuse("type");
    if (state == 2)
      reader.refuse("state");
    if (values.large)
      reader.refuse("controlSize");
  }
  ButtonLook button = readButtonLook(reader, type, look, builder);
  flags.set(CellBezel, button.bezel);
  object.setInteger("NSCellFlags", flags.value());
  object.setInteger("NSCellFlags2", flags2.value());
  setLargeSize(object, values);
  const bool box = button.box;
  // Apple's ibtool writes other flags and another button type for these.
  if (box && button.bezelStyle == 13)
    reader.refuse("bezelStyle");
  if (box)
    for (const char *attribute : {"image", "alternateImage"})
      if (reader.has(attribute))
        reader.refuse(attribute);
  if (box)
    button.flags |= CheckOrRadio;
  if (node.getParent() && node.getParent()->getName() == "button" &&
      builder.findNote(*node.getParent()))
    button.flags |= ImageHugsTitle;

  object.setObject("NSContents",
                   nib::makeLocalizedText(builder, node, "title",
                                          reader.string("title", "")));
  object.setObject("NSSupport", readFont(reader, ButtonFontFlags, builder));
  // The cells of a matrix have none.
  if (!inMatrix)
    object.setObject("NSControlView", builder.getParent(node));
  if (reader.has("image")) {
    // A symbol of the system says so on the cell.
    const bool symbol = reader.has("catalog");
    if (symbol)
      reader.expect("catalog", "system");
    object.setObject("NSNormalImage",
                     makeImage(reader, reader.text("image", ""), builder,
                               symbol));
  }
  if (const int64_t tag = reader.integer("tag", 0))
    object.setInteger("NSTag", tag);
  fillButtonKeys(
      reader, object, button,
      box ? makeBoxImage(type == "check" ? "NSSwitch" : "NSRadioButton",
                         builder)
          : nullptr,
      /*translate=*/true, builder);
}

} // namespace appkit
