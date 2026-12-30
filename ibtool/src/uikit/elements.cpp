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

#include "uikit/elements.h"

#include <algorithm>
#include <cstring>
#include <string>

#include "uikit/colors.h"
#include "uikit/constraints.h"
#include "uikit/guides.h"

namespace uikit {

const char *const ObjectsName = "objects";
const char *const TraitStoragesName = "traitStorages";

namespace {

const char *const SubviewConstraintsName = "subviewConstraints";

struct Size {
  double width, height;
};

struct Rect {
  double x, y;
  Size size;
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

void expect(document::Reader &reader, const char *attribute,
            const char *only) {
  if (reader.text(attribute, "") != only)
    reader.refuse(attribute);
}

// The frame of a view; false if it is missing or not usable.
bool readRect(document::Reader &reader, nib::Builder &builder, Rect &rect) {
  const document::Node *node = reader.child("rect", "frame");
  if (!node) {
    reader.refuseElement("without a frame is not supported");
    return false;
  }
  document::Reader frame(*node, builder.getPass().problems);
  rect.x = frame.number("x", 0);
  rect.y = frame.number("y", 0);
  rect.size.width = frame.number("width", 0);
  rect.size.height = frame.number("height", 0);
  if (rect.size.width > 0 && rect.size.height > 0)
    return true;
  frame.refuseElement("without a size is not supported");
  return false;
}

// The size that the view of a controller has in the NIB: the screen of the
// document's device. Without a device it is the size of the document, but
// 600 x 600 before iOS 17.
Size getViewSize(const Rect &rect, nib::Builder &builder) {
  const nib::Pass &pass = builder.getPass();
  document::Reader root(pass.document.getRoot(), pass.problems);
  const document::Node *node = root.child("device", "");
  if (!node) {
    if (pass.target.deployment >= target::Version(17, 0))
      return rect.size;
    return Size{600, 600};
  }
  document::Reader device(*node, pass.problems);
  expect(device, "orientation", "portrait");
  const document::Choice appearances[] = {
      {"light", 0}, {"dark", 1}, {nullptr, 0}};
  // The appearance in the editor.
  device.choice("appearance", appearances, 0);
  const std::string id = device.text("id", "");
  for (const auto &known : Devices)
    if (id == known.id)
      return known.size;
  device.refuse("id");
  return rect.size;
}

// UIBounds and UICenter: a byte for the type of the numbers, then doubles.
util::Bytes packDoubles(std::initializer_list<double> values) {
  util::Bytes data(1, 7);
  for (const double value : values) {
    uint64_t bits;
    static_assert(sizeof(bits) == sizeof(value), "a double of 64 bits");
    std::memcpy(&bits, &value, sizeof(bits));
    for (int i = 0; i < 8; ++i)
      data.push_back(static_cast<uint8_t>(bits >> (8 * i)));
  }
  return data;
}

void setGeometry(resources::Object &view, const Rect &rect) {
  const Size &size = rect.size;
  view.setData("UIBounds", packDoubles({0, 0, size.width, size.height}));
  view.setData("UICenter", packDoubles({rect.x + size.width / 2,
                                        rect.y + size.height / 2}));
}

// What all views of a document have.
void setCommon(resources::Object &view) {
  view.setBoolean("UIDeepDrawRect", true);
  view.setBoolean("UIOpaque", true);
  view.setBoolean("UIAutoresizeSubviews", true);
  view.setInteger("UIViewSemanticContentAttribute", 0);
  view.setObject("UIViewLargeContentStoredProperties", nullptr);
}

resources::Object *makeList(nib::Builder &builder,
                            const std::vector<resources::Object *> &items) {
  resources::Object *list = builder.getGraph().list("NSMutableArray");
  for (resources::Object *item : items)
    list->append(item);
  return list;
}

// A named color of a view, as iOS before 13.0 finds it.
void addTraitStorage(resources::Object &view, resources::Object &color,
                     nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *storage = graph.make("_UIColorAttributeTraitStorage",
                                          "_UIColorAttributeTraitStorage");
  storage->setObject("UIObject", &view);
  storage->setObject("UIKeyPath",
                     graph.text("NSString", "backgroundColor"));
  storage->setObject("UIRecords", graph.list("NSMutableArray"));
  storage->setObject("UINamedColor", &color);
  resources::Object *storages = graph.list("NSArray");
  storages->append(storage);

  resources::Object *entry =
      graph.make("_UITraitStorageList", "_UITraitStorageList");
  entry->setObject("UITopLevelObject", &view);
  entry->setObject("UITraitStorages", storages);
  entry->setObject("UIDescendants", graph.list("NSSet"));
  builder.getNamed(TraitStoragesName)->append(entry);
}

void readImageResource(const std::string &name, nib::Builder &builder) {
  const nib::Pass &pass = builder.getPass();
  document::Reader root(pass.document.getRoot(), pass.problems);
  const document::Node *resources = root.child("resources", "");
  if (!resources)
    return;
  document::Reader list(*resources, pass.problems);
  // The size that the editor knows of the image changes nothing.
  for (const document::Node *child : resources->getChildren()) {
    if (child->getName() != "image")
      continue;
    for (const auto &attribute : child->getAttributes()) {
      if (attribute.first == "name" && attribute.second == name) {
        document::Reader image(*child, pass.problems);
        image.text("name", "");
      }
    }
  }
}

void fillImageView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  Rect rect;
  if (!readRect(reader, builder, rect))
    return;
  setGeometry(object, rect);
  setCommon(object);

  // Only views that the constraints lay out are measured.
  expect(reader, "translatesAutoresizingMaskIntoConstraints", "NO");
  object.setBoolean("UIViewDoesNotTranslateAutoresizingMaskIntoConstraints",
                    true);
  // Right and bottom are flexible.
  object.setInteger("UIAutoresizingMask", 36);

  expect(reader, "userInteractionEnabled", "NO");
  object.setBoolean("UIUserInteractionDisabled", true);
  const document::Choice modes[] = {
      {"scaleToFill", 0}, {"scaleAspectFit", 1}, {nullptr, 0}};
  if (const int64_t mode = reader.choice("contentMode", modes, 0))
    object.setInteger("UIContentMode", mode);
  if (reader.flag("clipsSubviews", false))
    object.setBoolean("UIClipsToBounds", true);
  if (reader.has("horizontalHuggingPriority") ||
      reader.has("verticalHuggingPriority")) {
    expect(reader, "horizontalHuggingPriority", "251");
    expect(reader, "verticalHuggingPriority", "251");
    object.setObject("UIViewContentHuggingPriority",
                     builder.getGraph().text("NSString", "{251, 251}"));
  }

  const std::string name = reader.text("image", "");
  if (name.empty())
    reader.refuseElement("without an image is not supported");
  readImageResource(name, builder);
  resources::Graph &graph = builder.getGraph();
  resources::Object *image =
      graph.make("UIImageNibPlaceholder", "UIImageNibPlaceholder");
  image->setNumber("UIImageWidth", 1);
  image->setNumber("UIImageHeight", 1);
  image->setObject("UIResourceName", graph.text("NSString", name));
  image->setObject("UISystemSymbolResourceName", nullptr);
  image->setObject("UISymbolImageConfiguration", nullptr);
  image->setObject("UIResourceCatalogName", nullptr);
  object.setObject("UIImage", image);

  if (const document::Node *color = reader.child("color", "backgroundColor")) {
    if (!getColorName(*color).empty())
      builder.getPass().problems.add(
          *color, "A named color is only supported in the view of a "
                  "controller.");
    object.setObject("UIBackgroundColor", makeColor(*color, builder));
  }

  std::vector<const document::Node *> named;
  const std::vector<resources::Object *> constraints =
      makeConstraints(node, nullptr, nullptr, builder, named);
  if (!constraints.empty())
    object.setObject("UIViewAutolayoutConstraints",
                     makeList(builder, constraints));
  for (resources::Object *constraint : constraints)
    builder.getNamed(SubviewConstraintsName)->append(constraint);
}

// The one subview of the view of a controller, or null.
const document::Node *findSubview(document::Reader &reader,
                                  nib::Builder &builder) {
  const document::Node *list = reader.child("subviews", "");
  if (!list)
    return nullptr;
  document::Reader all(*list, builder.getPass().problems);
  if (list->getChildren().size() > 1) {
    all.refuseElement("with more than one view is not supported");
    return nullptr;
  }
  if (list->getChildren().empty())
    return nullptr;
  const document::Node *child = list->getChildren()[0];
  if (child->getName() == "imageView")
    return child;
  document::Reader other(*child, builder.getPass().problems);
  other.refuseElement("is not supported as a subview");
  return nullptr;
}

// The safe area of 'view', or null.
const document::Node *findSafeArea(document::Reader &reader,
                                   nib::Builder &builder) {
  const document::Node *guide = reader.child("viewLayoutGuide", "safeArea");
  if (builder.getPass().head.safeAreas != (guide != nullptr))
    reader.refuseElement("needs a safe area if and only if the document uses "
                         "safe areas");
  // Its "id" counts as read.
  if (guide)
    document::Reader entry(*guide, builder.getPass().problems);
  return guide;
}

void fillBackground(document::Reader &reader, resources::Object &view,
                    nib::Builder &builder) {
  const document::Node *node = reader.child("color", "backgroundColor");
  if (!node)
    return;
  resources::Object *color = makeColor(*node, builder);
  view.setObject("UIBackgroundColor", color);
  if (color && !getColorName(*node).empty() &&
      builder.getPass().target.runtime < target::Version(13, 0))
    addTraitStorage(view, *color, builder);
}

void fillView(document::Reader &reader, resources::Object &object,
              nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  expect(reader, "contentMode", "scaleToFill");

  Rect rect;
  if (!readRect(reader, builder, rect))
    return;
  if (rect.x != 0 || rect.y != 0)
    reader.refuseElement("away from the origin is not supported");
  const Size size = getViewSize(rect, builder);
  setGeometry(object, Rect{0, 0, size});
  setCommon(object);

  if (const document::Node *mask =
          reader.child("autoresizingMask", "autoresizingMask")) {
    document::Reader flags(*mask, builder.getPass().problems);
    expect(flags, "widthSizable", "YES");
    expect(flags, "heightSizable", "YES");
  } else {
    reader.refuseElement("without an autoresizing mask is not supported");
  }
  object.setInteger("UIAutoresizingMask", 18);
  fillBackground(reader, object, builder);

  resources::Graph &graph = builder.getGraph();
  builder.getNamed(SubviewConstraintsName) = graph.list("NSArray");
  const document::Node *child = findSubview(reader, builder);
  const document::Node *guide = findSafeArea(reader, builder);
  resources::Object *childObject = nullptr;
  // The frames of the subviews stay as in the document, whatever the screen.
  if (child)
    childObject = builder.compile(*child);

  std::vector<const document::Node *> named;
  const std::vector<resources::Object *> constraints =
      makeConstraints(node, child, guide, builder, named);
  // Its constraints name a view that does not translate its mask.
  if (child && std::find(named.begin(), named.end(), child) == named.end())
    reader.refuseElement("with a subview that no constraint of the view "
                         "names is not supported");

  resources::Object &objects = *builder.getNamed(ObjectsName);
  if (guide)
    objects.append(makeEmptyGuide(builder));
  resources::Object *all = graph.list("NSMutableArray");
  std::vector<resources::Object *> supports;
  if (!builder.getPass().head.safeAreas)
    supports = makeSupportGuides(object, *all, builder);
  for (resources::Object *constraint : constraints) {
    all->append(constraint);
    objects.append(constraint);
  }
  if (!all->getItems().empty())
    object.setObject("UIViewAutolayoutConstraints", all);

  std::vector<resources::Object *> subviews;
  if (childObject)
    subviews.push_back(childObject);
  subviews.insert(subviews.end(), supports.begin(), supports.end());
  if (!subviews.empty())
    object.setObject("UISubviews", makeList(builder, subviews));
  for (resources::Object *subview : supports)
    objects.append(subview);
  if (childObject) {
    objects.append(childObject);
    const auto &own =
        builder.getNamed(SubviewConstraintsName)->getItems();
    for (const resources::Object *constraint : own)
      objects.append(const_cast<resources::Object *>(constraint));
  }

  if (guide && std::find(named.begin(), named.end(), guide) != named.end())
    object.setObject("UIViewLayoutGuides",
                     makeList(builder, {builder.compile(*guide)}));
}

void fillSafeAreaGuide(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  if (resources::Object *view =
          builder.getObject(*reader.getNode().getParent()))
    fillSafeArea(object, *view, builder);
}

} // unnamed namespace

const nib::Element Elements[] = {
    {"view", "UIView", nib::makePlain, fillView},
    {"imageView", "UIImageView", nib::makePlain, fillImageView},
    {"viewLayoutGuide", "UILayoutGuide", nib::makePlain, fillSafeAreaGuide},
};

const size_t ElementCount = sizeof(Elements) / sizeof(Elements[0]);

} // namespace uikit
