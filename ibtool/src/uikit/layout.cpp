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

namespace {

struct Size {
  double width, height;
};

// The sizes of the screens in portrait, as Xcode 27.3 has them. They are not
// all those of the hardware.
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
  const document::Node *node = root.child("device", "");
  if (!node) {
    if (target.deployment >= target::Version(17, 0))
      return own;
    return Size{600, 600};
  }
  document::Reader device(*node, problems);
  device.expect("orientation", "portrait");
  const document::Choice appearances[] = {
      {"light", 0}, {"dark", 1}, {nullptr, 0}};
  // The appearance in the editor.
  device.choice("appearance", appearances, 0);
  readAdaptation(device, problems);
  const std::string id = device.text("id", "");
  for (const auto &known : Devices)
    if (id == known.id)
      return known.size;
  device.refuse("id");
  return own;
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

} // unnamed namespace

void readAdaptation(document::Reader &device, document::Problems &problems) {
  const document::Node *node = device.child("adaptation", "");
  if (node &&
      document::Reader(*node, problems).text("id", "") != "fullscreen")
    device.refuseElement("with another adaptation than full screen is not "
                         "supported");
}

void layOut(const document::Document &document, const target::Target &target,
            const document::Node &view, document::Problems &problems,
            nib::Frames &frames) {
  frames.read(view, false, problems);
  for (const document::Node *list : view.getChildren())
    if (list->getName() == "subviews")
      for (const document::Node *subview : list->getChildren())
        if (subview->getName() == "imageView")
          frames.read(*subview, false, problems);

  const nib::Rect *own = frames.find(view);
  if (!own)
    return;
  if (own->x != 0 || own->y != 0)
    document::Reader(view, problems)
        .refuseElement("away from the origin is not supported");
  const Size size = getViewSize(Size{own->width, own->height}, document,
                                target, problems);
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
