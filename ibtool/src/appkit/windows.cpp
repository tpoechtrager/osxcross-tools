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

// NSWindowTemplate, which makes a window when the NIB is loaded.

#include "appkit/elements.h"

#include <cmath>
#include <string>

#include "appkit/colors.h"
#include "appkit/constraints.h"
#include "appkit/flags.h"
#include "appkit/views.h"
#include "nib/custom-class.h"
#include "nib/localized-text.h"
#include "target/class-names.h"

namespace appkit {

namespace {

// Whether the content view has constraints and they give everything directly
// in it a frame. A window then may have another size than the view: with views
// that follow their autoresizing masks, Apple's ibtool lays them out and rounds
// what AppKit would not.
bool isLaidOut(const document::Node &view, nib::Builder &builder) {
  if (!builder.isLaidOut(view))
    return false;
  for (const document::Node *child : getViewsBelow(view))
    if (isTranslated(*child) || !hasGivenFrame(*child, builder))
      return false;
  return true;
}

// NSWTFlags.
const uint32_t NotHiddenOnToolTips = 0x2000;
const uint32_t NoShadow = 0x1000;
const uint32_t KeyViewLoop = 0x800;
const uint32_t PinnedLeft = 0x80000;
const uint32_t PinnedRight = 0x100000;
const uint32_t PinnedTop = 0x200000;
const uint32_t PinnedBottom = 0x400000;
const uint32_t Always = 0x20000000;
const uint32_t NotReleased = 0x40000000;
const uint32_t HidesOnDeactivate = 0x80000000;

struct Mask {
  const char *attribute;
  uint32_t mask;
};

const uint32_t Titled = 1;
const uint32_t Resizable = 8;
const uint32_t Utility = 16;
const uint32_t HudWindow = 8192;

const Mask StyleMasks[] = {{"titled", Titled},
                           {"closable", 2},
                           {"miniaturizable", 4},
                           {"resizable", Resizable},
                           {"utility", Utility},
                           {"documentModal", 64},
                           {"nonactivatingPanel", 128},
                           {"HUD", HudWindow},
                           {"fullSizeContentView", 32768}};

// The height of the title bar, which the largest and smallest size include.
// A utility or HUD panel has a lower one; the custom class of a subclass of
// NSPanel does not count.
const int TitleBar = 32;
const int UtilityPanelTitleBar = 24;
const int HudPanelTitleBar = 19;

// NSWindowCollectionBehavior of <windowCollectionBehavior>, 0 without it.
uint32_t readCollectionBehavior(document::Reader &reader,
                                nib::Builder &builder) {
  const document::Node *node =
      reader.child("windowCollectionBehavior", "collectionBehavior");
  if (!node)
    return 0;
  document::Reader behavior(*node, builder.getPass().problems);
  const struct {
    const char *name;
    uint32_t bit;
  } flags[] = {{"canJoinAllSpaces", 1},
               {"moveToActiveSpace", 2},
               {"managed", 4},
               {"transient", 8},
               {"stationary", 16},
               {"participatesInCycle", 32},
               {"ignoresCycle", 64},
               {"fullScreenPrimary", 128},
               {"fullScreenAuxiliary", 256},
               {"fullScreenNone", 512},
               {"fullScreenAllowsTiling", 2048},
               {"fullScreenDisallowsTiling", 4096}};
  uint32_t value = 0;
  for (const auto &flag : flags)
    if (behavior.flag(flag.name, false))
      value |= flag.bit;
  return value;
}

uint32_t readStyleMask(document::Reader &reader, nib::Builder &builder) {
  const document::Node *node =
      reader.child("windowStyleMask", "styleMask");
  if (!node)
    return 0;
  document::Reader mask(*node, builder.getPass().problems);
  uint32_t result = 0;
  for (const Mask &entry : StyleMasks)
    if (mask.yes(entry.attribute))
      result |= entry.mask;
  return result;
}

struct Struts {
  bool left, right, top, bottom;
};

// The sides of the screen that the window keeps its distance to; none
// without the element, which centers it.
Struts readStruts(document::Reader &reader, nib::Builder &builder,
                  bool &present) {
  Struts struts = {false, false, false, false};
  const document::Node *node =
      reader.child("windowPositionMask", "initialPositionMask");
  present = node != nullptr;
  if (!node)
    return struts;
  document::Reader mask(*node, builder.getPass().problems);
  struts.left = mask.yes("leftStrut");
  struts.right = mask.yes("rightStrut");
  struts.top = mask.yes("topStrut");
  struts.bottom = mask.yes("bottomStrut");
  return struts;
}

// A <rect> of the window; all zero without it.
nib::Rect readRect(document::Reader &reader, const char *key,
                   nib::Builder &builder) {
  nib::Rect rect = {0, 0, 0, 0};
  const document::Node *node = reader.child("rect", key);
  if (!node)
    return rect;
  document::Reader entry(*node, builder.getPass().problems);
  rect.x = entry.number("x", 0);
  rect.y = entry.number("y", 0);
  rect.width = entry.number("width", 0);
  rect.height = entry.number("height", 0);
  if (!(rect.width > 0 && rect.height > 0))
    entry.refuseElement("without a size is not supported");
  else if (!isKeptRect(rect))
    entry.refuseElement("that large is not supported");
  return rect;
}

// The NSAppearance of this name, one for all windows with it. The tint color,
// which all share, is the one that Apple's ibtool 27.3 writes.
resources::Object *makeAppearance(const std::string &name,
                                  nib::Builder &builder) {
  resources::Object *&appearance = builder.getNamed("appearance:" + name);
  if (appearance)
    return appearance;
  resources::Graph &graph = builder.getGraph();
  resources::Object *&tint = builder.getNamed("appearance:tint");
  if (!tint) {
    const auto data = [](const std::string &text) {
      return util::Bytes(text.begin(), text.end());
    };
    tint = graph.make("NSColor", "NSColor");
    tint->setInteger("NSColorSpace", 1);
    tint->setData("NSRGB", data(std::string("0.04081478715 0.3748140335 "
                                            "0.998367548") +
                                '\0'));
    tint->setObject("NSCustomColorSpace", makeRgbSpace(builder));
    tint->setData("NSComponents", data("0 0.4784313725 1 1"));
    tint->setData("NSLinearExposure", data("1"));
  }
  appearance = graph.make("NSAppearance", "NSAppearance");
  appearance->setObject("NSAppearanceName", graph.text("NSString", name));
  appearance->setObject("NSAppearanceTintColor", tint);
  return appearance;
}

// The <value key="minSize"> or "maxSize".
bool readSize(document::Reader &reader, const char *key,
              nib::Builder &builder, double &width, double &height) {
  const document::Node *node = reader.child("value", key);
  if (!node)
    return false;
  document::Reader value(*node, builder.getPass().problems);
  value.expect("type", "size");
  readDimensions(value, width, height);
  // Measured from 1 up to the largest size that Apple's tool writes itself.
  const double largest = 10000000000000;
  if (width < 1 || height < 1 || width > largest || height > largest)
    value.refuseElement("with this size is not supported");
  return true;
}

void setSizes(document::Reader &reader, resources::Object &object,
              int title, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const auto text = [&](double width, double height) {
    return graph.text("NSString", formatSize(width, height));
  };
  double width = 0, height = 0;
  const bool hasMin = readSize(reader, "minSize", builder, width, height);
  if (hasMin) {
    object.setObject("NSWindowContentMinSize", text(width, height));
    object.setObject("NSMinSize", text(width, height + title));
  }
  if (readSize(reader, "maxSize", builder, width, height)) {
    object.setObject("NSWindowContentMaxSize", text(width, height));
    object.setObject("NSMaxSize", text(width, height + title));
  } else {
    object.setObject("NSMaxSize",
                     graph.text("NSString",
                                "{10000000000000, 10000000000000}"));
  }
}

uint32_t readWindowFlags(document::Reader &reader, const Struts &struts,
                         bool positioned) {
  Flags flags(Always);
  flags.set(NotReleased, !reader.flag("releasedWhenClosed", true));
  // A side is pinned by its strut, or if the opposite one has none either.
  // The left and bottom struts alone, where a window is by default, pin none
  // (all sixteen combinations measured).
  if (!positioned || !struts.left || !struts.bottom || struts.right ||
      struts.top) {
    flags.set(PinnedLeft, !positioned || struts.left || !struts.right);
    flags.set(PinnedRight, !positioned || struts.right || !struts.left);
    flags.set(PinnedTop, !positioned || struts.top || !struts.bottom);
    flags.set(PinnedBottom, !positioned || struts.bottom || !struts.top);
  }
  flags.set(KeyViewLoop,
            reader.flag("autorecalculatesKeyViewLoop", true));
  flags.set(NoShadow, !reader.flag("hasShadow", true));
  flags.set(NotHiddenOnToolTips,
            reader.flag("allowsToolTipsWhenApplicationIsInactive", true));
  flags.set(HidesOnDeactivate, reader.flag("hidesOnDeactivate", false));
  return static_cast<uint32_t>(flags.value());
}

} // unnamed namespace

resources::Object *createWindow(document::Reader &,
                                const nib::Element &element,
                                nib::Builder &builder) {
  return builder.getGraph().make(element.className, element.className);
}

void fillWindow(document::Reader &reader, resources::Object &object,
                nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node &node = reader.getNode();
  const auto text = [&](const std::string &value) {
    return graph.text("NSString", value);
  };

  const uint32_t style = readStyleMask(reader, builder);
  if (style)
    object.setInteger("NSWindowStyleMask", style);
  const bool titled = style & Titled;
  if ((style & Resizable) && !titled)
    object.setBoolean("NSWindowAllowNontitledResizable", true);
  object.setInteger("NSWindowBacking", 2);

  bool positioned = false;
  const Struts struts = readStruts(reader, builder, positioned);
  nib::Rect content = readRect(reader, "contentRect", builder);
  const nib::Rect screen = readRect(reader, "screenRect", builder);
  if (!(content.width > 0))
    reader.refuseElement("without the size of its content is not supported");
  // Apple's ibtool rounds the content view up.
  if (content.width != std::floor(content.width) ||
      content.height != std::floor(content.height))
    reader.refuseElement("with a content of a fractional size is not "
                         "supported");
  // A side without a strut on it or on the other one is centered.
  if (!struts.left && !struts.right)
    content.x = screen.x + (screen.width - content.width) / 2;
  if (!struts.top && !struts.bottom)
    content.y = screen.y + (screen.height - content.height) / 2;
  if ((!struts.left && !struts.right) || (!struts.top && !struts.bottom))
    if (!(screen.width > 0 && screen.height > 0))
      reader.refuseElement("that is centered needs the size of the screen");
  object.setObject("NSWindowRect", text(formatRect(content)));
  object.setInteger("NSWTFlags", static_cast<int32_t>(readWindowFlags(
                                     reader, struts, positioned)));

  object.setObject("NSWindowTitle",
                   nib::makeLocalizedText(builder, node, "title",
                                          reader.text("title", "")));
  object.setObject("NSWindowSubtitle", text(""));
  std::string className = "NSWindow";
  if (reader.has("customClass") || reader.has("customModule") ||
      reader.has("customModuleProvider")) {
    const nib::ClassAttributes attributes = nib::readClass(reader);
    nib::checkCustomClass(reader, attributes, "NSPanel");
    if (!attributes.name.empty()) {
      className = target::getCustomClass(
                      attributes.name, attributes.module,
                      attributes.targetProvider, builder.getPass().target)
                      .name;
      object.setObject("IBClassReference",
                       nib::makeClassReference(builder, attributes));
    }
  }
  object.setObject("NSWindowClass", text(className));
  object.setObject("NSViewClass", nullptr);
  object.setObject("NSUserInterfaceItemIdentifier",
                   reader.has("identifier")
                       ? text(reader.text("identifier", ""))
                       : nullptr);

  const document::Node *view = reader.child("view", "contentView");
  if (!view) {
    // That of a window controller is made for it.
    object.setObject("NSWindowView", builder.getNamed(ContentViewName));
  } else {
    builder.setParent(*view, &object);
    object.setObject("NSWindowView", builder.compile(*view));
    // Apple's ibtool lays out a view of another size. With constraints for
    // all of it, the window gives it its size when the NIB is loaded, and the
    // frame of the document is kept.
    const nib::Rect *frame = builder.getPass().frames.find(*view);
    const nib::Rect given = readRect(reader, "contentRect", builder);
    const bool laidOut = isLaidOut(*view, builder);
    if (frame && (frame->x || frame->y ||
                  (!laidOut && (frame->width != given.width ||
                                frame->height != given.height))))
      reader.refuseElement("with a content view of another size than its "
                           "content is not supported");
  }

  object.setObject("NSScreenRect",
                   text(formatRect(screen)));
  const document::Choice appearances[] = {
      {"aqua", 1}, {"darkAqua", 2}, {nullptr, 0}};
  if (const int64_t appearance =
          reader.choice("appearanceType", appearances, 0))
    object.setObject("NSAppearance",
                     makeAppearance(appearance == 1
                                        ? "NSAppearanceNameAqua"
                                        : "NSAppearanceNameDarkAqua",
                                    builder));
  int title = titled ? TitleBar : 0;
  if (titled && className == "NSPanel") {
    if (style & HudWindow)
      title = HudPanelTitleBar;
    else if (style & Utility)
      title = UtilityPanelTitleBar;
  }
  setSizes(reader, object, title, builder);
  if (reader.has("frameAutosaveName"))
    object.setObject("NSFrameAutosaveName",
                     text(reader.text("frameAutosaveName", "")));
  object.setBoolean("NSWindowIsRestorable",
                    reader.flag("restorable", true));
  // A storyboard has them only from macOS 15.0 on.
  if (!builder.getPass().head.storyboard ||
      builder.getPass().target.deployment >= target::Version(15, 0)) {
    object.setObject("NSMinFullScreenContentSize", text("{0, 0}"));
    object.setObject("NSMaxFullScreenContentSize", text("{0, 0}"));
  }
  const document::Choice tabbing[] = {
      {"preferred", 1}, {"disallowed", 2}, {nullptr, 0}};
  if (reader.has("tabbingMode"))
    object.setInteger("NSWindowTabbingMode",
                      reader.choice("tabbingMode", tabbing, 0));
  const document::Choice toolbars[] = {{"preference", 2}, {nullptr, 0}};
  if (reader.has("toolbarStyle"))
    object.setInteger("NSWindowToolbarStyle",
                      reader.choice("toolbarStyle", toolbars, 0));
  if (reader.flag("titlebarAppearsTransparent", false))
    object.setBoolean("NSTitlebarAppearsTransparent", true);

  const uint32_t behavior = readCollectionBehavior(reader, builder);
  if (behavior)
    object.setInteger("NSWindowCollectionBehavior", behavior);

  // These change nothing.
  if (reader.has("animationBehavior"))
    reader.expect("animationBehavior", "default");
  if (reader.has("oneShot"))
    reader.expect("oneShot", "NO");
  if (reader.has("showsToolbarButton"))
    reader.expect("showsToolbarButton", "NO");

  if (reader.flag("visibleAtLaunch", true))
    builder.getVisibleWindows().push_back(&object);
}

} // namespace appkit
