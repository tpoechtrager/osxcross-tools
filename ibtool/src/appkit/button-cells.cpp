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

// What NSButtonCell and NSPopUpButtonCell share.

#include "appkit/button-cells.h"

#include "appkit/images.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// Bits of NSButtonFlags.
const uint32_t PushIn = 0x80000000;
const uint32_t ChangeContents = 0x40000000;
const uint32_t ChangeBackground = 0x20000000;
const uint32_t ChangeGray = 0x10000000;
const uint32_t LightByContents = 0x8000000;
const uint32_t LightByBackground = 0x4000000;
const uint32_t LightByGray = 0x2000000;
const uint32_t HasBorder = 0x800000;
const uint32_t KeepsImage = 0x1000;
const uint32_t Inset2 = 0x4000;

// Bits of NSButtonFlags2.
const uint32_t RoundedFlags = 0x1;
// Of a recessed button.
const uint32_t Recessed = 0x8;
// Below macOS 15.0, Apple's ibtool takes what is special about some buttons
// from the bezel style or the behavior, from then on from the type.
const target::Version ByType(15, 0);

struct Bit {
  const char *attribute;
  uint32_t mask;
};

const Bit Behaviors[] = {{"pushIn", PushIn},
                         {"changeContents", ChangeContents},
                         {"changeBackground", ChangeBackground},
                         {"changeGray", ChangeGray},
                         {"lightByContents", LightByContents},
                         {"lightByBackground", LightByBackground},
                         {"lightByGray", LightByGray},
                         {"doesNotDimImage", KeepsImage}};

const Bit Modifiers[] = {{"shift", 0x2000000},
                         {"control", 0x4000000},
                         {"option", 0x8000000},
                         {"command", 0x10000000}};

struct BezelStyle {
  const char *name;
  int value;      // NSBezelStyle
  uint32_t flags; // of NSButtonFlags2
  // The priorities of such a button with a border.
  int horizontalHugging, verticalHugging;
};

const BezelStyle BezelStyles[] = {
    {"", 0, 0, 250, 750},
    {"rounded", 1, RoundedFlags, 250, 750},
    {"regularSquare", 2, 0x2, 250, 250},
    {"disclosure", 5, 0x5, 750, 750},
    {"shadowlessSquare", 6, 0x6, 250, 250},
    {"circular", 7, 0x7, 750, 750},
    {"texturedSquare", 8, 0x20, 250, 250},
    {"helpButton", 9, 0x21, 750, 750},
    {"smallSquare", 10, 0x22, 250, 250},
    {"texturedRounded", 11, 0x23, 250, 750},
    {"roundedRect", 12, 0x24, 250, 750},
    {"recessed", 13, 0x25, 250, 750}};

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
    return PushIn | LightByBackground | LightByGray;
  document::Reader behavior(*node, builder.getPass().problems);
  uint32_t result = 0;
  for (const Bit &bit : Behaviors)
    if (behavior.yes(bit.attribute))
      result |= bit.mask;
  return result;
}

// NSAuxButtonType, which follows from the behavior and in one case from
// whether it is a disclosure button.
int getAuxType(uint32_t behavior, bool disclosure) {
  const uint32_t light = LightByBackground | LightByGray;
  const uint32_t change = ChangeBackground | ChangeGray;
  if (behavior == LightByContents)
    return 5;
  if (behavior == (PushIn | ChangeContents | LightByContents))
    return 2;
  if (behavior == (PushIn | light))
    return 7;
  if (behavior == (change | light))
    return 6;
  if (behavior == (PushIn | change | light))
    return 1;
  if (disclosure && behavior == (PushIn | change | LightByContents))
    return 2;
  return 0;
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

// The title that a button shows while it is pressed or on. With line breaks,
// it can be a <mutableString>.
std::string readAlternateTitle(document::Reader &cell,
                               nib::Builder &builder) {
  const document::Node *node = cell.child("mutableString", "alternateTitle");
  if (!node)
    return cell.string("alternateTitle", "");
  if (cell.has("alternateTitle"))
    cell.refuse("alternateTitle");
  return document::Reader(*node, builder.getPass().problems).content();
}

} // unnamed namespace

ButtonLook readButtonLook(document::Reader &cell, const std::string &type,
                          CellLook &look, nib::Builder &builder) {
  ButtonLook result;
  const uint32_t behavior = readBehavior(cell, builder);
  const BezelStyle &style = readBezelStyle(cell);
  const document::Choice borders[] = {
      {"border", 1}, {"bezel", 2}, {"borderAndBezel", 3}, {nullptr, 0}};
  const int64_t borderStyle = cell.choice("borderStyle", borders, 0);
  const bool border = borderStyle & 1;
  result.bezel = borderStyle & 2;
  const document::Choice insets[] = {{"0", 0}, {"2", 1}, {nullptr, 0}};
  result.flags = behavior;
  if (border)
    result.flags |= HasBorder;
  if (cell.choice("inset", insets, 0))
    result.flags |= Inset2;
  result.flags |= static_cast<uint32_t>(
      cell.choice("imagePosition", ImagePositions, 0));

  const document::Choice scalings[] = {{"proportionallyDown", 0x80},
                                       {"proportionallyUpOrDown", 0x40},
                                       {"axesIndependently", 0xC0},
                                       {"none", 0},
                                       {nullptr, 0}};
  // A border without a bezel style has the bit of the rounded one.
  result.flags2 = style.value || !border ? style.flags : RoundedFlags;
  const bool byType = builder.getPass().target.deployment >= ByType;
  if (byType ? type == "recessed" : style.value == 13)
    result.flags2 |= Recessed;
  result.flags2 |=
      static_cast<uint32_t>(cell.choice("imageScaling", scalings, 0));
  result.flags2 |= readModifiers(cell, builder);

  result.bezelStyle = style.value;
  result.type = getAuxType(
      behavior, byType ? type == "disclosureTriangle" : style.value == 5);
  // Apple's ibtool ignores the size of a circular button with a border.
  if (style.value == 7 && border &&
      (look.values.size || look.values.large))
    cell.refuse("controlSize");

  const bool boxBehavior =
      behavior == (ChangeContents | KeepsImage | LightByContents);
  const bool boxType = type == "check" || type == "radio";
  result.box = boxType && (byType || boxBehavior);
  if (boxType && boxBehavior)
    result.type = type == "check" ? 3 : 4;
  look.horizontalHugging = border ? style.horizontalHugging : 250;
  look.hugging = border ? style.verticalHugging : 250;
  return result;
}

void checkButtonType(document::Reader &cell, const std::string &type) {
  for (const char *name :
       {"push", "check", "radio", "bevel", "square", "help", "disclosure",
        "disclosureTriangle", "inline", "recessed", "roundRect",
        "smallSquare", "roundTextured", "squareTextured", "textured",
        "roundedRect"})
    if (type == name)
      return;
  cell.refuse("type");
}

void fillButtonKeys(document::Reader &cell, resources::Object &object,
                    const ButtonLook &look, resources::Object *box,
                    bool translate, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  if (box)
    object.setObject("NSAlternateImage", box);
  else if (cell.has("alternateImage"))
    object.setObject(
        "NSAlternateImage",
        makeImage(cell, cell.text("alternateImage", ""), builder));
  const std::string title = readAlternateTitle(cell, builder);
  object.setObject("NSAlternateContents",
                   translate ? nib::makeLocalizedText(builder, cell.getNode(),
                                                      "alternateTitle", title)
                             : graph.text("NSString", title));
  setButtonKeys(object, look, cell.string("keyEquivalent", ""), builder);
}

void setButtonKeys(resources::Object &object, const ButtonLook &look,
                   const std::string &keyEquivalent, nib::Builder &builder) {
  object.setInteger("NSButtonFlags", Flags(look.flags).value());
  object.setInteger("NSButtonFlags2", Flags(look.flags2).value());
  object.setInteger("NSBezelStyle", look.bezelStyle);
  object.setObject("NSKeyEquivalent",
                   builder.getGraph().text("NSString", keyEquivalent));
  object.setInteger("NSPeriodicDelay", 400);
  object.setInteger("NSPeriodicInterval", 75);
  object.setInteger("NSAuxButtonType", look.type);
}

} // namespace appkit
