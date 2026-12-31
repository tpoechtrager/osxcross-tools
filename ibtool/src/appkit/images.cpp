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

// NSImageView, NSImageCell and the images that the NIB names.

#include "appkit/images.h"

#include "appkit/controls.h"
#include "appkit/elements.h"
#include "common/base/util/text.h"
#include "document/resources.h"

namespace appkit {

namespace {

// The sizes that Apple's ibtool 27.3 writes for images of the system, whatever
// the size in the <resources> of the document is.
const struct {
  const char *name;
  int width, height;
} SystemImages[] = {
    {"NSActionTemplate", 19, 19},
    {"NSAddTemplate", 18, 16},
    {"NSAdvanced", 32, 32},
    {"NSApplicationIcon", 32, 32},
    {"NSCaution", 32, 32},
    {"NSComputer", 32, 32},
    {"NSFolder", 32, 32},
    {"NSFollowLinkFreestandingTemplate", 19, 19},
    {"NSGoLeftTemplate", 12, 16},
    {"NSGoRightTemplate", 12, 16},
    {"NSInfo", 32, 32},
    {"NSLockLockedTemplate", 16, 18},
    {"NSNetwork", 32, 32},
    {"NSPreferencesGeneral", 32, 32},
    {"NSQuickLookTemplate", 27, 16},
    {"NSRefreshTemplate", 17, 20},
    {"NSRemoveTemplate", 18, 4},
    {"NSRevealFreestandingTemplate", 19, 19},
    {"NSShareTemplate", 19, 22},
    {"NSSmartBadgeTemplate", 14, 14},
    {"NSStatusAvailable", 16, 16},
    {"NSStopProgressTemplate", 17, 15},
    {"NSUser", 32, 32},
};

// Bits of NSCellFlags of an editable image. Below macOS 15.0 it says that it
// is selectable, too.
const uint32_t Editable = 0x10200000;
const uint32_t Selectable = 0x1;
const target::Version NoSelectable(15, 0);

} // unnamed namespace

resources::Object *makeImage(document::Reader &reader, const std::string &name,
                             nib::Builder &builder) {
  resources::Object *&image = builder.getNamed("image:" + name);
  if (image)
    return image;

  const nib::Pass &pass = builder.getPass();
  double width = 0, height = 0;
  const document::Node *resource = document::findResource(
      pass.document, "image", name, pass.problems);
  if (resource) {
    document::Reader entry(*resource, pass.problems);
    width = entry.number("width", 0);
    height = entry.number("height", 0);
  }
  // Names that start with "NS" are those of AppKit.
  const bool system = util::startsWith(name, "NS");
  if (system) {
    width = height = 0;
    for (const auto &entry : SystemImages) {
      if (name != entry.name)
        continue;
      width = entry.width;
      height = entry.height;
    }
  }
  if (!(width > 0 && height > 0)) {
    reader.refuseElement("uses the image \"" + name +
                         "\", whose size is not known");
    return nullptr;
  }

  resources::Graph &graph = builder.getGraph();
  resources::Object *size = graph.make("NSValue", "NSValue");
  size->setInteger("NS.special", 2); // a size
  size->setObject("NS.sizeval",
                  graph.text("NSString", formatSize(width, height)));
  image = graph.make("NSCustomResource", "NSCustomResource");
  image->setObject("NSClassName", graph.text("NSString", "NSImage"));
  image->setObject("NSResourceName", graph.text("NSString", name));
  image->setObject("IBNamespaceID",
                   system ? graph.text("NSString", "system") : nullptr);
  image->setObject("IBDesignSize", size);
  image->setObject("IBDesignImageConfiguration", nullptr);
  return image;
}

void fillImageView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  // What can be dragged into an image view.
  resources::Object *types = graph.list("NSMutableSet");
  for (const char *type :
       {"Apple PDF pasteboard type", "Apple PICT pasteboard type",
        "Apple PNG pasteboard type", "NSFilenamesPboardType",
        "NeXT TIFF v4.0 pasteboard type",
        "com.apple.NSFilePromiseItemMetaData",
        "com.apple.pasteboard.promised-file-content-type",
        "dyn.ah62d4rv4gu8yc6durvwwa3xmrvw1gkdusm1044pxqyuha2pxsvw0e55bsmwca7"
        "d3sbwu"})
    types->append(graph.text("NSString", type));
  object.setObject("NSDragTypes", types);

  const CellLook *cell = compileCell(reader, object, "imageCell", builder);
  if (!cell)
    return;
  const ViewClass view = {0, 250, 250, true};
  fillControlKeys(reader, object, *cell, view, builder);
  object.setBoolean("NSEditable", true);
  object.setInteger("NSImageViewPlaceholderPrecedence", 0);
  object.setObject("IBNSShadowedSymbolConfiguration", nullptr);
}

void fillImageCell(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  Flags flags, flags2;
  const CellValues &values = readCell(reader, builder).values;
  // Apple's ibtool does not give it to the image view.
  if (values.singleLine)
    reader.refuse("usesSingleLineMode");
  setCellBits(values, flags, flags2);
  readCellFlags(reader, flags, flags2);
  if (reader.flag("editable", false)) {
    flags.set(Editable);
    flags.set(Selectable,
              builder.getPass().target.deployment < NoSelectable);
  }
  object.setInteger("NSCellFlags", flags.value());
  object.setInteger("NSCellFlags2", flags2.value());
  if (reader.has("image"))
    object.setObject("NSContents",
                     makeImage(reader, reader.text("image", ""), builder));
  object.setObject("NSControlView",
                   builder.getParent(reader.getNode()));
  const document::Choice alignments[] = {{"top", 1}, {nullptr, 0}};
  object.setInteger("NSAlign",
                    reader.choice("imageAlignment", alignments, 0));
  const document::Choice scalings[] = {{"proportionallyDown", 0},
                                       {"axesIndependently", 1},
                                       {"proportionallyUpOrDown", 3},
                                       {nullptr, 0}};
  object.setInteger("NSScale", reader.choice("imageScaling", scalings, 2));
  const document::Choice frames[] = {{"photo", 1}, {nullptr, 0}};
  object.setInteger("NSStyle",
                    reader.choice("imageFrameStyle", frames, 0));
  object.setBoolean("NSAnimates", reader.flag("animates", false));
  object.setInteger("NSImageAnimation", -1);
}

} // namespace appkit
