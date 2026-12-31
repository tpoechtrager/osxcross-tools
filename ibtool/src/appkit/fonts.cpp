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

struct Font {
  const char *metaFont;
  int size; // the first row of a metaFont has the size without "size"
  const char *name;
  int flags; // NSfFlags
};

const char Regular[] = ".AppleSystemUIFont";
const char Bold[] = ".AppleSystemUIFontBold";

// Measured with Xcode 27.3.
const Font Fonts[] = {
    {"system", 13, Regular, 1044},
    {"system", 9, Regular, 3614},
    {"system", 11, Regular, 3100},
    {"system", 16, Regular, 1044},
    {"smallSystem", 11, Regular, 3100},
    {"miniSystem", 9, Regular, 3614},
    {"message", 13, Regular, 1558},
    {"message", 11, Regular, 1558},
    {"menu", 13, Regular, 1301},
    {"menu", 11, Regular, 1301},
    {"controlContent", 12, Regular, 2586},
    {"controlContent", 11, Regular, 2586},
    {"label", 10, Regular, 2843},
    {"palette", 11, Regular, 1815},
    {"toolTip", 11, Regular, 2329},
    {"menuBar", 14, Regular, 4112},
    {"systemBold", 13, Bold, 2072},
    {"systemBold", 11, Bold, 3357},
    {"smallSystemBold", 11, Bold, 3357},
};

} // unnamed namespace

resources::Object *readFont(document::Reader &reader, nib::Builder &builder) {
  const document::Node *node = reader.child("font", "font");
  if (!node) {
    reader.refuseElement("without a font is not supported");
    return nullptr;
  }
  document::Reader font(*node, builder.getPass().problems);
  const std::string metaFont = font.text("metaFont", "");
  const bool sized = font.has("size");
  const double size = font.number("size", 0);

  for (const Font &entry : Fonts) {
    if (metaFont != entry.metaFont || (sized && size != entry.size))
      continue;
    resources::Object *&object = builder.getNamed(
        std::string("font:") + entry.name + ":" +
        std::to_string(entry.size) + ":" + std::to_string(entry.flags));
    if (object)
      return object;
    resources::Graph &graph = builder.getGraph();
    object = graph.make("NSFont", "NSFont");
    object->setObject("NSName", graph.text("NSString", entry.name));
    object->setNumber("NSSize", entry.size);
    object->setInteger("NSfFlags", entry.flags);
    return object;
  }
  font.refuseElement("with this metaFont and size is not supported");
  return nullptr;
}

} // namespace appkit
