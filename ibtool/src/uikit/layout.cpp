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

#include "uikit/layout.h"

#include <string>

#include "document/reader.h"

namespace uikit {

void readDeviceDisplay(document::Reader &device) {
  // Of an iPad.
  const document::Choice layouts[] = {{"fullscreen", 0},
                                      {"onethird", 1},
                                      {"half", 2},
                                      {"twothirds", 3},
                                      {nullptr, 0}};
  device.choice("layout", layouts, 0);
  const document::Choice modes[] = {{"macOS", 0}, {nullptr, 0}};
  device.choice("renderMode", modes, 0);
  const document::Choice appearances[] = {
      {"light", 0}, {"dark", 1}, {nullptr, 0}};
  device.choice("appearance", appearances, 0);
}

void readAccessibilityOverrides(document::Reader &root,
                                document::Problems &problems) {
  const document::Node *node = root.child("accessibilityOverrides", "");
  if (!node)
    return;
  document::Reader overrides(*node, problems);
  overrides.flag("isEnabled", false);
  const int64_t size = overrides.integer("dynamicTypePreference", 0);
  if (size < 0 || size > 11)
    overrides.refuse("dynamicTypePreference");
}

namespace {

struct Size {
  double width, height;
};

// The sizes of the screens in portrait, as Xcode 27.3 has them; landscape
// swaps them. They are not all those of the hardware.
const struct {
  const char *id;
  Size size;
} Devices[] = {
    {"ipad9_7", {768, 1024}},   {"retina4_0", {320, 568}},
    {"retina4_7", {375, 667}},  {"retina5_5", {414, 736}},
    {"retina5_9", {375, 812}},  {"retina6_1", {414, 896}},
    {"retina6_12", {393, 852}}, {"retina6_3", {402, 874}},
    {"retina6_5", {414, 896}},  {"retina6_7", {430, 932}},
    {"retina6_72", {393, 852}}, {"retina6_9", {440, 956}}};

// The size that the view of a controller has in the NIB: the screen of the
// document's device. Without a device it is the size of the document, but
// 600 x 600 before iOS 17.
Size getViewSize(const Size &own, const document::Document &document,
                 const target::Target &target, document::Problems &problems) {
  document::Reader root(document.getRoot(), problems);
  readAccessibilityOverrides(root, problems);
  const document::Node *node = root.child("device", "");
  if (!node) {
    if (target.deployment >= target::Version(17, 0))
      return own;
    return Size{600, 600};
  }
  document::Reader device(*node, problems);
  const document::Choice orientations[] = {
      {"portrait", 0}, {"landscape", 1}, {nullptr, 0}};
  const bool landscape = device.choice("orientation", orientations, 0) == 1;
  readDeviceDisplay(device);
  readAdaptation(device, problems);
  const std::string id = device.text("id", "");
  // A Mac has one size in portrait, which is wider than high.
  if (id == "mac" && !landscape)
    return Size{800, 600};
  for (const auto &known : Devices)
    if (id == known.id)
      return landscape ? Size{known.size.height, known.size.width}
                       : known.size;
  device.refuse("id");
  return own;
}

// Whether the views of the view of a controller keep their frames when it gets
// another size. Apple's ibtool applies the autoresizing mask of a view, also
// of one that does not translate it, and keeps the frame of a view without a
// mask, whatever their constraints say. In a view that does not resize its
// subviews, it keeps all frames.
void checkResizing(const document::Node &view, const Size &change,
                   document::Problems &problems) {
  const std::string *resizes =
      document::findValue(view, "autoresizesSubviews");
  if (resizes && *resizes == "NO")
    return;
  for (const document::Node *list : view.getChildren()) {
    if (list->getName() != "subviews")
      continue;
    for (const document::Node *subview : list->getChildren()) {
      const document::Node *mask =
          document::findChild(*subview, "autoresizingMask",
                              "autoresizingMask");
      if (!mask)
        continue;
      const auto has = [mask](const char *name) {
        const std::string *value = document::findValue(*mask, name);
        return value && *value == "YES";
      };
      if ((change.width != 0 &&
           (has("widthSizable") || has("flexibleMinX"))) ||
          (change.height != 0 &&
           (has("heightSizable") || has("flexibleMinY"))))
        document::Reader(*subview, problems)
            .refuseElement("that the size of the screen moves or resizes is "
                           "not supported");
    }
  }
}

} // unnamed namespace

bool readFreeformSize(const document::Node &controller,
                      document::Problems &problems, double &width,
                      double &height) {
  const document::Node *size =
      document::findChild(controller, "size", "freeformSize");
  if (!size)
    return false;
  document::Reader values(*size, problems);
  width = values.number("width", 0);
  height = values.number("height", 0);
  if (width > 0 && height > 0)
    return true;
  values.refuseElement("of a controller without a size is not supported");
  return false;
}

// The bars that the editor draws around a view change nothing: "nil" for none,
// or a bar with the attributes that were measured. Two bars at one place were
// not.
void readSimulatedBars(document::Reader &reader,
                       document::Problems &problems) {
  for (const char *key :
       {"simulatedStatusBarMetrics", "simulatedTopBarMetrics",
        "simulatedBottomBarMetrics"})
    if (const document::Node *none = reader.child("nil", key))
      document::Reader metrics(*none, problems);
  const struct {
    const char *element, *key, *attribute, *value;
  } bars[] = {
      {"simulatedStatusBarMetrics", "simulatedStatusBarMetrics", nullptr,
       nullptr},
      {"simulatedNavigationBarMetrics", "simulatedTopBarMetrics", "prompted",
       "NO"},
      {"simulatedTabBarMetrics", "simulatedBottomBarMetrics", nullptr,
       nullptr},
      {"simulatedToolbarMetrics", "simulatedBottomBarMetrics", "barStyle",
       "black"}};
  for (const char *key : {"simulatedStatusBarMetrics",
                          "simulatedTopBarMetrics",
                          "simulatedBottomBarMetrics"}) {
    int places = 0;
    for (const document::Node *child : reader.getNode().getChildren())
      places += child->getKey() == key;
    if (places > 1)
      reader.refuseElement("with two bars at one place is not supported");
  }
  for (const auto &bar : bars)
    if (const document::Node *node = reader.child(bar.element, bar.key)) {
      document::Reader metrics(*node, problems);
      if (bar.attribute && metrics.has(bar.attribute))
        metrics.expect(bar.attribute, bar.value);
      metrics.flag("translucent", false);
    }
}

void readAdaptation(document::Reader &device, document::Problems &problems) {
  const document::Node *node = device.child("adaptation", "");
  if (node &&
      document::Reader(*node, problems).text("id", "") != "fullscreen")
    device.refuseElement("with another adaptation than full screen is not "
                         "supported");
}

void readUnusedDevice(const document::Document &document,
                      const target::Target &target,
                      document::Problems &problems) {
  getViewSize(Size{0, 0}, document, target, problems);
}

void sizeControllerView(const document::Document &document,
                        const target::Target &target,
                        const document::Node &view,
                        const document::Node *container,
                        document::Problems &problems, nib::Frames &frames) {
  const nib::Rect *own = frames.find(view);
  if (!own)
    return;
  if (own->x != 0 || own->y != 0)
    document::Reader(view, problems)
        .refuseElement("away from the origin is not supported");
  Size size = getViewSize(Size{own->width, own->height}, document, target,
                          problems);
  if (container) {
    const nib::Rect *frame = frames.find(*container);
    // Without a device it was not measured.
    if (!frame || !document::findChild(document.getRoot(), "device", ""))
      document::Reader(view, problems)
          .refuseElement("in a container is not supported here");
    else
      size = Size{frame->width, frame->height};
  }
  // A size that the controller has of its own goes before that of the screen,
  // but without a device from iOS 17.0 on the view keeps its own.
  Size other = {0, 0};
  if (readFreeformSize(*view.getParent(), problems, other.width,
                       other.height) &&
      (document::findChild(document.getRoot(), "device", "") ||
       target.deployment < target::Version(17, 0)))
    size = other;
  checkResizing(view, Size{size.width - own->width, size.height - own->height},
                problems);
  frames.set(view, nib::Rect{0, 0, size.width, size.height});
}

void layOutTopView(const document::Document &document,
                   const target::Target &target, const document::Node &view,
                   const nib::Frames &frames, document::Problems &problems) {
  document::Reader reader(view, problems);
  // Both only say that the editor does not give the view the size.
  bool ownSize = false;
  for (const char *element : {"freeformSimulatedSizeMetrics", "nil"})
    if (const document::Node *node =
            reader.child(element, "simulatedDestinationMetrics")) {
      document::Reader metrics(*node, problems);
      ownSize = true;
    }
  readSimulatedBars(reader, problems);
  const nib::Rect *own = frames.find(view);
  if (!own || ownSize || target.deployment >= target::Version(17, 0))
    return;
  const Size size = getViewSize(Size{own->width, own->height}, document,
                                target, problems);
  if (size.width != own->width || size.height != own->height)
    reader.refuseElement("of another size than the screen is not supported "
                         "before iOS 17.0");
}

} // namespace uikit
