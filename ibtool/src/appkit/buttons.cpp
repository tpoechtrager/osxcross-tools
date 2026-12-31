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

#include <cstring>
#include <string>

#include "appkit/controls.h"
#include "appkit/fonts.h"
#include "appkit/images.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// Bits of NSButtonFlags.
const uint32_t PushIn = 0x80000000;
const uint32_t ChangeContents = 0x40000000;
const uint32_t LightByContents = 0x8000000;
const uint32_t LightByBackground = 0x4000000;
const uint32_t LightByGray = 0x2000000;
const uint32_t HasBorder = 0x800000;
const uint32_t KeepsImage = 0x1000;
const uint32_t Inset2 = 0x4000;
const uint32_t CheckOrRadio = 0x100;

struct Bit {
  const char *attribute;
  uint32_t mask;
};

const Bit Behaviors[] = {{"pushIn", PushIn},
                         {"changeContents", ChangeContents},
                         {"changeBackground", 0x20000000},
                         {"changeGray", 0x10000000},
                         {"lightByContents", LightByContents},
                         {"lightByBackground", LightByBackground},
                         {"lightByGray", LightByGray},
                         {"doesNotDimImage", KeepsImage}};

// Bits of NSButtonFlags2.
const Bit Modifiers[] = {{"shift", 0x2000000},
                         {"control", 0x4000000},
                         {"option", 0x8000000},
                         {"command", 0x10000000}};

const uint32_t RoundedFlags = 0x1;

struct BezelStyle {
  const char *name;
  int value;      // NSBezelStyle
  uint32_t flags; // of NSButtonFlags2
  // The vertical hugging priority of such a button with a border; 0 is not
  // known.
  int hugging;
};

const BezelStyle BezelStyles[] = {
    {"", 0, 0, 750},
    {"rounded", 1, RoundedFlags, 750},
    {"regularSquare", 2, 0x2, 250},
    {"disclosure", 5, 0x5, 0},
    {"shadowlessSquare", 6, 0x6, 250},
    {"circular", 7, 0x7, 0},
    {"texturedSquare", 8, 0x20, 250},
    {"helpButton", 9, 0x21, 0},
    {"smallSquare", 10, 0x22, 250},
    {"texturedRounded", 11, 0x23, 750},
    {"roundedRect", 12, 0x24, 750},
    {"recessed", 13, 0x2D, 750}};

// The bit of NSButtonFlags of each value.
const document::Choice ImagePositions[] = {
    {"left", 0x380000},    {"leading", 0x380000}, {"right", 0x280000},
    {"trailing", 0x280000}, {"above", 0x80000},   {"below", 0x180000},
    {"only", 0x400000},    {"overlaps", 0x480000}, {nullptr, 0}};

const BezelStyle &readBezelStyle(document::Reader &cell) {
  const std::string name = cell.text("bezelStyle", "");
  for (const BezelStyle &style : BezelStyles)
    if (name == style.name)
      return style;
  cell.refuse("bezelStyle");
  return BezelStyles[0];
}

// What the element <behavior> says, as bits of NSButtonFlags.
uint32_t readBehavior(document::Reader &cell, nib::Builder &builder) {
  const document::Node *node = cell.child("behavior", "behavior");
  if (!node)
    return 0;
  document::Reader behavior(*node, builder.getPass().problems);
  uint32_t result = 0;
  for (const Bit &bit : Behaviors)
    if (behavior.yes(bit.attribute))
      result |= bit.mask;
  return result;
}

// NSAuxButtonType, which follows from the type and the behavior together.
// Only the usual pairs are known; -1 for the others.
int getButtonType(const std::string &type, uint32_t behavior) {
  const uint32_t push = PushIn | LightByBackground | LightByGray;
  const uint32_t box = ChangeContents | KeepsImage | LightByContents;
  if (behavior == box)
    return type == "check" ? 3 : type == "radio" ? 4 : -1;
  if (behavior != push)
    return -1;
  for (const char *name : {"push", "bevel", "help", "square", "roundRect",
                           "smallSquare", "roundTextured"})
    if (type == name)
      return 7;
  return -1;
}

uint32_t readModifiers(document::Reader &cell, nib::Builder &builder) {
  const document::Node *node =
      cell.child("modifierMask", "keyEquivalentModifierMask");
  if (!node)
    return 0;
  document::Reader mask(*node, builder.getPass().problems);
  uint32_t result = 0;
  for (const Bit &modifier : Modifiers)
    if (mask.yes(modifier.attribute))
      result |= modifier.mask;
  return result;
}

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

} // unnamed namespace

void fillButton(document::Reader &reader, resources::Object &object,
                nib::Builder &builder) {
  const CellLook *cell =
      compileCell(reader, object, "buttonCell", builder);
  if (!cell)
    return;
  const ViewClass view = {0, 250, cell->hugging, true};
  fillControlKeys(reader, object, *cell, view, builder);
  object.setObject("IBNSShadowedSymbolConfiguration", nullptr);
}

void fillButtonCell(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node &node = reader.getNode();
  Flags flags(CellAlways), flags2, buttonFlags, buttonFlags2;
  CellLook &look = readCell(reader, builder);
  const CellValues &values = look.values;
  if (values.singleLine)
    reader.refuse("usesSingleLineMode");
  setCellBits(values, flags, flags2);
  readCellFlags(reader, flags, flags2);
  object.setInteger("NSCellFlags", flags.value());
  object.setInteger("NSCellFlags2", flags2.value());

  const std::string type = reader.text("type", "");
  const BezelStyle &style = readBezelStyle(reader);
  const uint32_t behavior = readBehavior(reader, builder);
  const int buttonType = getButtonType(type, behavior);
  if (buttonType < 0)
    reader.refuseElement("of this type and behavior is not supported");
  const bool box = buttonType == 3 || buttonType == 4;
  // Apple's ibtool writes other flags and another button type for these.
  if (box && std::strcmp(style.name, "recessed") == 0)
    reader.refuse("bezelStyle");
  if (box && reader.has("image"))
    reader.refuse("image");

  buttonFlags.set(behavior);
  buttonFlags.set(CheckOrRadio, box);
  const document::Choice borders[] = {{"border", 1}, {nullptr, 0}};
  const bool border = reader.choice("borderStyle", borders, 0) != 0;
  buttonFlags.set(HasBorder, border);
  // The vertical priority of the button depends on its look.
  look.hugging = border ? style.hugging : 250;
  if (!look.hugging) {
    reader.refuse("bezelStyle");
    look.hugging = 750;
  }
  const document::Choice insets[] = {{"0", 0}, {"2", 1}, {nullptr, 0}};
  buttonFlags.set(Inset2, reader.choice("inset", insets, 0) != 0);
  buttonFlags.set(static_cast<uint32_t>(
      reader.choice("imagePosition", ImagePositions, 0)));
  const document::Choice scalings[] = {{"proportionallyDown", 0x80},
                                       {"proportionallyUpOrDown", 0x40},
                                       {"axesIndependently", 0xC0},
                                       {"none", 0},
                                       {nullptr, 0}};
  buttonFlags2.set(
      static_cast<uint32_t>(reader.choice("imageScaling", scalings, 0)));
  // A border without a bezel style has the bit of the rounded one.
  buttonFlags2.set(style.value || !border ? style.flags : RoundedFlags);
  buttonFlags2.set(readModifiers(reader, builder));

  object.setObject("NSContents",
                   nib::makeLocalizedText(builder, node, "title",
                                          reader.string("title", "")));
  object.setObject("NSSupport", readFont(reader, ButtonFontFlags, builder));
  object.setObject("NSControlView", builder.getParent(node));
  if (reader.has("image"))
    object.setObject("NSNormalImage",
                     makeImage(reader, reader.text("image", ""), builder));
  if (const int64_t tag = reader.integer("tag", 0))
    object.setInteger("NSTag", tag);
  object.setInteger("NSButtonFlags", buttonFlags.value());
  object.setInteger("NSButtonFlags2", buttonFlags2.value());
  object.setInteger("NSBezelStyle", style.value);
  if (box)
    object.setObject("NSAlternateImage",
                     makeBoxImage(buttonType == 3 ? "NSSwitch"
                                                  : "NSRadioButton",
                                  builder));
  object.setObject("NSAlternateContents", graph.text("NSString", ""));
  object.setObject("NSKeyEquivalent",
                   graph.text("NSString", reader.string("keyEquivalent", "")));
  object.setInteger("NSPeriodicDelay", 400);
  object.setInteger("NSPeriodicInterval", 75);
  object.setInteger("NSAuxButtonType", buttonType);
}

} // namespace appkit
