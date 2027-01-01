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
    {"NSBonjour", 32, 32},
    {"NSBookmarksTemplate", 22, 17},
    {"NSCaution", 32, 32},
    {"NSColorPanel", 32, 32},
    {"NSColumnViewTemplate", 24, 17},
    {"NSComputer", 32, 32},
    {"NSEnterFullScreenTemplate", 20, 18},
    {"NSEveryone", 32, 32},
    {"NSExitFullScreenTemplate", 20, 18},
    {"NSFlowViewTemplate", 18, 10},
    {"NSFolder", 32, 32},
    {"NSFollowLinkFreestandingTemplate", 19, 19},
    {"NSFontPanel", 32, 32},
    {"NSGoLeftTemplate", 12, 16},
    {"NSGoRightTemplate", 12, 16},
    {"NSHomeTemplate", 24, 20},
    {"NSIChatTheaterTemplate", 15, 13},
    {"NSIconViewTemplate", 19, 17},
    {"NSInfo", 32, 32},
    {"NSInvalidDataFreestandingTemplate", 19, 19},
    {"NSLeftFacingTriangleTemplate", 12, 16},
    {"NSListViewTemplate", 21, 14},
    {"NSLockLockedTemplate", 16, 18},
    {"NSLockUnlockedTemplate", 21, 18},
    {"NSMenuMixedStateTemplate", 18, 4},
    {"NSMenuOnStateTemplate", 18, 16},
    {"NSMobileMe", 32, 32},
    {"NSMultipleDocuments", 32, 32},
    {"NSNetwork", 32, 32},
    {"NSPathTemplate", 25, 14},
    {"NSPreferencesGeneral", 32, 32},
    {"NSQuickLookTemplate", 27, 16},
    {"NSRefreshFreestandingTemplate", 19, 19},
    {"NSRefreshTemplate", 17, 20},
    {"NSRemoveTemplate", 18, 4},
    {"NSRevealFreestandingTemplate", 19, 19},
    {"NSRightFacingTriangleTemplate", 12, 16},
    {"NSShareTemplate", 19, 22},
    {"NSSlideshowTemplate", 24, 17},
    {"NSSmartBadgeTemplate", 14, 14},
    {"NSStatusAvailable", 16, 16},
    {"NSStatusNone", 16, 16},
    {"NSStatusPartiallyAvailable", 16, 16},
    {"NSStatusUnavailable", 16, 16},
    {"NSStopProgressFreestandingTemplate", 19, 19},
    {"NSStopProgressTemplate", 17, 15},
    {"NSTouchBarAddDetailTemplate", 19, 19},
    {"NSTrashEmpty", 32, 32},
    {"NSTrashFull", 32, 32},
    {"NSUser", 32, 32},
    {"NSUserAccounts", 32, 32},
    {"NSUserGroup", 32, 32},
    {"NSUserGuest", 32, 32},
};

// The symbols whose size is known to be 32 by 32, as ibtool 27.3 writes it,
// whatever the size in the <resources> is.
const char *const Symbols[] = {
    "10.arrow.trianglehead.clockwise", "10.arrow.trianglehead.counterclockwise",
    "airplay.audio", "antenna.radiowaves.left.and.right", "apple.terminal",
    "applescript.fill", "arrow.2.squarepath", "arrow.backward.to.line",
    "arrow.clockwise", "arrow.clockwise.circle", "arrow.clockwise.circle.fill",
    "arrow.down", "arrow.down.circle", "arrow.down.doc",
    "arrow.down.forward.and.arrow.up.backward", "arrow.down.to.line",
    "arrow.forward.circle", "arrow.forward.folder", "arrow.forward.to.line",
    "arrow.left.arrow.right", "arrow.right.and.line.vertical.and.arrow.left",
    "arrow.trianglehead.2.clockwise.rotate.90", "arrow.up",
    "arrow.up.arrow.down", "arrow.up.doc", "arrow.up.left.and.arrow.down.right",
    "arrow.up.to.line", "backward.fill", "bandage", "bell", "book.pages",
    "bubble.left.and.bubble.right", "character.book.closed", "character.bubble",
    "character.cursor.ibeam", "character.textbox", "chart.bar",
    "checkmark.square.fill", "chevron.down", "chevron.down.circle",
    "chevron.forward", "chevron.up", "circle", "circle.dashed",
    "command.square", "curlybraces", "cursorarrow.rays", "decrease.indent",
    "doc.badge.plus", "document", "document.on.clipboard",
    "document.on.document", "document.on.trash", "ellipsis", "ellipsis.circle",
    "ellipsis.curlybraces", "eraser", "exclamationmark.triangle",
    "exclamationmark.triangle.fill", "eye", "eyedropper.halffull",
    "filemenu.and.selection", "finder", "folder", "folder.badge.gear",
    "folder.badge.person.crop", "folder.fill", "forward.fill",
    "gamecontroller.fill", "gear", "gearshape", "globe",
    "hand.thumbsdown.hand.thumbsup", "heart", "heart.fill", "highlighter",
    "house", "increase.indent", "infinity", "info.circle",
    "inset.filled.bottomhalf.tophalf.rectangle",
    "inset.filled.bottomthird.rectangle", "inset.filled.leadingthird.rectangle",
    "inset.filled.rectangle.portrait",
    "inset.filled.tophalf.bottomhalf.rectangle",
    "inset.filled.topthird.rectangle", "keyboard", "line.3.horizontal",
    "line.3.horizontal.decrease", "list.bullet", "list.bullet.indent",
    "macwindow.badge.plus", "magnifyingglass", "megaphone", "minus.circle.fill",
    "mug", "multiply.circle", "multiply.circle.fill", "number", "numbers",
    "numbers.rectangle", "opticaldisc", "paintbrush", "paperplane",
    "paperplane.fill", "paragraphsign", "pause", "pause.circle.fill", "pencil",
    "pencil.slash", "percent", "pin", "placeholdertext.fill", "play",
    "play.circle.fill", "play.fill", "plus", "plus.square.dashed",
    "plus.square.on.square", "plusminus.circle", "power", "puzzlepiece",
    "rectangle", "rectangle.and.text.magnifyingglass", "rectangle.on.rectangle",
    "rectangle.portrait.on.rectangle.portrait", "rectangle.split.1x2",
    "rectangle.split.2x1", "repeat", "restart", "return", "safari",
    "safari.fill", "shuffle", "sidebar.leading", "sidebar.trailing", "sparkles",
    "sparkles.square.filled.on.square", "speaker.wave.3.fill",
    "square.and.arrow.down", "square.and.arrow.up", "square.and.arrow.up.fill",
    "square.and.pencil", "square.split.1x2", "square.split.2x1", "star",
    "star.fill", "stopwatch", "suit.heart.fill", "text.alignleft",
    "text.alignright", "text.append", "text.bubble", "text.line.magnify",
    "text.page.badge.magnifyingglass", "text.redaction", "text.viewfinder",
    "textformat", "textformat.characters",
    "textformat.characters.arrow.left.and.right", "textformat.size",
    "textformat.size.larger", "textformat.size.smaller", "tortoise", "trash",
    "trash.circle.fill", "xmark.circle",};

// Bits of NSCellFlags of an editable image. Below macOS 15.0 it says that it
// is selectable, too.
const uint32_t Editable = 0x10200000;
const uint32_t Selectable = 0x1;
const target::Version NoSelectable(15, 0);

} // unnamed namespace

resources::Object *makeImage(document::Reader &reader, const std::string &name,
                             nib::Builder &builder, bool symbol) {
  resources::Object *&image =
      builder.getNamed((symbol ? "symbol:" : "image:") + name);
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
    if (symbol)
      entry.expect("catalog", "system");
  }
  // Names that start with "NS" are those of AppKit.
  const bool system = symbol || util::startsWith(name, "NS");
  if (symbol) {
    width = height = 0;
    for (const char *known : Symbols)
      if (name == known)
        width = height = 32;
  } else if (system) {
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
  if (symbol)
    image->setObject("NSCatalogName", graph.text("NSString", "system"));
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

  const Control control = fillControl(
      reader, object, "imageCell",
      [](const CellLook &) { return ViewClass{0, 250, 250, true}; }, builder);
  if (!control.look)
    return;
  fillIdentifier(reader, control, builder);
  object.setBoolean("NSEditable", true);
  object.setInteger("NSImageViewPlaceholderPrecedence", 0);
  object.setObject("IBNSShadowedSymbolConfiguration", nullptr);
}

void fillImageCell(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  Flags flags, flags2;
  const CellValues &values =
      readCell(reader, builder, LineBreakMode).values;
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
  // In a table column, that is the table.
  resources::Object *view = builder.getSuperview(reader.getNode());
  object.setObject("NSControlView",
                   view ? view : builder.getParent(reader.getNode()));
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
  // In the NIB of a prototype view, Apple's ibtool has it animate, even if
  // the cell says that it does not.
  // In a storyboard or prototype view, images animate.
  const bool inStoryboard =
      builder.isPrototype() || builder.getPass().head.storyboard;
  const bool animates = reader.flag("animates", inStoryboard);
  if (inStoryboard && !animates)
    reader.refuse("animates");
  object.setBoolean("NSAnimates", animates);
  object.setInteger("NSImageAnimation", -1);
}

} // namespace appkit
