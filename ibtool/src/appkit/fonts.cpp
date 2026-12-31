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

// The system fonts by their metaFont and size.

#include "appkit/fonts.h"

#include <string>

namespace appkit {

namespace {

struct Size {
  int size;
  int flags; // NSfFlags
  // One object for all cells with this font in a NIB, else each has its own.
  bool shared;
};

// The flags of the system font follow its size.
const Size Regular[] = {{9, 3614, true},  {10, 1044, true},
                        {11, 3100, true}, {12, 4883, true},
                        {13, 1044, true}, {14, 1044, true},
                        {15, 1044, true}, {16, 1044, true},
                        {18, 1044, true}, {24, 1044, true},
                        {36, 1044, true}, {0, 0, false}};
const Size Bold[] = {{9, 3871, true},
                     {11, 3357, true},
                     {13, 2072, true},
                     {24, 2072, true},
                     {0, 0, false}};

// The other metaFonts have the same flags in these sizes. Apple's ibtool
// shares their fonts in one size only, or in none that was measured.
const Size Message[] = {{11, 1558, false}, {13, 1558, true}, {0, 0, false}};
const Size Menu[] = {{11, 1301, false}, {13, 1301, true}, {0, 0, false}};
const Size Content[] = {
    {11, 2586, false}, {12, 2586, true}, {13, 2586, false}, {0, 0, false}};
const Size Label[] = {
    {10, 2843, true}, {11, 2843, false}, {13, 2843, false}, {0, 0, false}};
const Size Palette[] = {{11, 1815, true}, {13, 1815, false}, {0, 0, false}};
const Size ToolTip[] = {{11, 2329, true}, {13, 2329, false}, {0, 0, false}};
const Size MenuBar[] = {
    {11, 4112, false}, {13, 4112, true}, {14, 4112, false}, {0, 0, false}};

// Without a size, Apple's ibtool writes a size that is no number for
// "systemSemibold".
const Size Medium[] = {{13, 5908, true}, {0, 0, false}};
const Size Semibold[] = {{11, 6164, true}, {13, 6164, true}, {0, 0, false}};

const char RegularName[] = ".AppleSystemUIFont";
const char BoldName[] = ".AppleSystemUIFontBold";

struct Font {
  const char *metaFont;
  int standard; // the size without "size"
  const char *name;
  const Size *sizes;
};

// Measured with Xcode 27.3.
const Font Fonts[] = {
    {"system", 13, RegularName, Regular},
    {"smallSystem", 11, RegularName, Regular},
    {"miniSystem", 9, RegularName, Regular},
    {"message", 13, RegularName, Message},
    {"menu", 13, RegularName, Menu},
    {"controlContent", 12, RegularName, Content},
    {"label", 10, RegularName, Label},
    {"palette", 11, RegularName, Palette},
    {"toolTip", 11, RegularName, ToolTip},
    {"menuBar", 14, RegularName, MenuBar},
    {"systemBold", 13, BoldName, Bold},
    {"smallSystemBold", 11, BoldName, Bold},
    {"miniSystemBold", 9, BoldName, Bold},
    {"systemMedium", 0, ".AppleSystemUIFontMedium", Medium},
    {"systemSemibold", 0, ".AppleSystemUIFontDemi", Semibold},
};

// The size of the default font of a button.
const int ButtonSize = 13;

resources::Object *makeFont(const char *name, int size, int flags,
                            nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *object = graph.make("NSFont", "NSFont");
  object->setObject("NSName", graph.text("NSString", name));
  object->setNumber("NSSize", size);
  object->setInteger("NSfFlags", flags);
  return object;
}

} // unnamed namespace

resources::Object *makeSystemFont(const char *name, int size, int flags,
                                  nib::Builder &builder) {
  resources::Object *&object = builder.getNamed(
      std::string("font:") + name + ":" + std::to_string(size) + ":" +
      std::to_string(flags));
  if (!object)
    object = makeFont(name, size, flags, builder);
  return object;
}

resources::Object *readFont(document::Reader &reader, int standardFlags,
                            nib::Builder &builder) {
  const document::Node *node = reader.child("font", "font");
  if (!node) {
    reader.refuseElement("without a font is not supported");
    return nullptr;
  }
  document::Reader font(*node, builder.getPass().problems);
  // The font that follows the appearance, measured for text fields, whatever
  // the size of the control. A button with it got another object.
  if (!standardFlags && !font.has("metaFont") &&
      font.flag("usesAppearanceFont", false)) {
    resources::Object *&shared = builder.getNamed("appearanceFont");
    if (!shared) {
      shared = makeFont(RegularName, ButtonSize, ButtonFontFlags, builder);
      shared->setBoolean("NSFontUsesAppearanceFontSize", true);
    }
    return shared;
  }
  const std::string metaFont = font.text("metaFont", "");
  const bool sized = font.has("size");
  const double size = font.number("size", 0);

  for (const Font &entry : Fonts) {
    if (metaFont != entry.metaFont)
      continue;
    for (const Size *at = entry.sizes; at->size; ++at) {
      if (at->size != (sized ? size : entry.standard))
        continue;
      // A cell with a default font of the system in this size has that
      // font.
      if (standardFlags && entry.name == RegularName &&
          at->size == ButtonSize)
        return makeSystemFont(entry.name, at->size, standardFlags, builder);
      if (at->shared)
        return makeSystemFont(entry.name, at->size, at->flags, builder);
      return makeFont(entry.name, at->size, at->flags, builder);
    }
  }
  font.refuseElement("with this metaFont and size is not supported");
  return nullptr;
}

} // namespace appkit
