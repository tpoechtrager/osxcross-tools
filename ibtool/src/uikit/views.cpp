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

#include "uikit/views.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "uikit/colors.h"
#include "uikit/constraints.h"
#include "uikit/guides.h"

namespace uikit {

const char *const ObjectsName = "objects";
const char *const TraitStoragesName = "traitStorages";

namespace {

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

void setGeometry(document::Reader &reader, resources::Object &view,
                 const nib::Rect &rect) {
  const double x = rect.x + rect.width / 2, y = rect.y + rect.height / 2;
  if (!std::isfinite(x) || !std::isfinite(y))
    reader.refuseElement("with a frame this large is not supported");
  view.setData("UIBounds", packDoubles({0, 0, rect.width, rect.height}));
  view.setData("UICenter", packDoubles({x, y}));
}

// What all views of a document have.
void setCommon(resources::Object &view) {
  view.setBoolean("UIDeepDrawRect", true);
  view.setBoolean("UIOpaque", true);
  view.setBoolean("UIAutoresizeSubviews", true);
  view.setInteger("UIViewSemanticContentAttribute", 0);
  view.setObject("UIViewLargeContentStoredProperties", nullptr);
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

// The subviews of the view of a controller. Of more than one the order in the
// archive is not measured.
std::vector<const document::Node *> findSubviews(document::Reader &reader,
                                                 nib::Builder &builder) {
  std::vector<const document::Node *> subviews;
  const document::Node *list = reader.child("subviews", "");
  if (!list)
    return subviews;
  document::Reader all(*list, builder.getPass().problems);
  if (list->getChildren().size() > 1) {
    all.refuseElement("with more than one view is not supported");
    return subviews;
  }
  for (const document::Node *child : list->getChildren()) {
    if (child->getName() == "imageView") {
      subviews.push_back(child);
      continue;
    }
    document::Reader other(*child, builder.getPass().problems);
    other.refuseElement("is not supported as a subview");
  }
  return subviews;
}

// The safe area of 'view', or null.
const document::Node *findSafeArea(document::Reader &reader,
                                   nib::Builder &builder) {
  const document::Node *guide = reader.child("viewLayoutGuide", "safeArea");
  if (builder.getPass().head.safeAreas != (guide != nullptr))
    reader.refuseElement("needs a safe area if and only if the document uses "
                         "safe areas");
  if (guide)
    document::Reader(*guide, builder.getPass().problems).requireID();
  return guide;
}

void fillBackground(document::Reader &reader, resources::Object &view,
                    nib::Builder &builder) {
  const document::Node *node = reader.child("color", "backgroundColor");
  if (!node)
    return;
  const Color color = makeColor(*node, builder);
  view.setObject("UIBackgroundColor", color.object);
  if (color.object && color.kind == Color::NAMED &&
      builder.getPass().target.runtime < target::Version(13, 0))
    addTraitStorage(view, *color.object, builder);
}

} // unnamed namespace

bool setViewValues(document::Reader &reader, resources::Object &view,
                   nib::Builder &builder) {
  const nib::Rect *rect = builder.getPass().frames.find(reader.getNode());
  if (!rect) {
    reader.refuseElement("without a frame is not supported");
    return false;
  }
  setGeometry(reader, view, *rect);
  setCommon(view);
  return true;
}

resources::Object *makeList(nib::Builder &builder,
                            const std::vector<resources::Object *> &items) {
  resources::Object *list = builder.getGraph().list("NSMutableArray");
  for (resources::Object *item : items)
    list->append(item);
  return list;
}

void fillView(document::Reader &reader, resources::Object &object,
              nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  reader.expect("contentMode", "scaleToFill");

  if (!setViewValues(reader, object, builder))
    return;

  if (const document::Node *mask =
          reader.child("autoresizingMask", "autoresizingMask")) {
    document::Reader flags(*mask, builder.getPass().problems);
    flags.expect("widthSizable", "YES");
    flags.expect("heightSizable", "YES");
  } else {
    reader.refuseElement("without an autoresizing mask is not supported");
  }
  object.setInteger("UIAutoresizingMask", 18);
  fillBackground(reader, object, builder);

  resources::Graph &graph = builder.getGraph();
  const std::vector<const document::Node *> subviews =
      findSubviews(reader, builder);
  const document::Node *guide = findSafeArea(reader, builder);
  // The frames of the subviews stay as in the document, whatever the screen.
  std::vector<resources::Object *> children;
  for (const document::Node *subview : subviews)
    if (resources::Object *child = builder.compile(*subview))
      children.push_back(child);

  std::vector<const document::Node *> named;
  const std::vector<resources::Object *> constraints =
      makeConstraints(node, subviews, guide, builder, named);
  // Its constraints name a view that does not translate its mask.
  for (const document::Node *subview : subviews)
    if (std::find(named.begin(), named.end(), subview) == named.end())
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

  std::vector<resources::Object *> views = children;
  views.insert(views.end(), supports.begin(), supports.end());
  if (!views.empty())
    object.setObject("UISubviews", makeList(builder, views));
  for (resources::Object *support : supports)
    objects.append(support);
  for (const document::Node *subview : subviews) {
    resources::Object *child = builder.findObject(*subview);
    if (!child)
      continue;
    objects.append(child);
    for (resources::Object *constraint : builder.getConstraints(*subview))
      objects.append(constraint);
  }

  if (guide && std::find(named.begin(), named.end(), guide) != named.end())
    object.setObject("UIViewLayoutGuides",
                     makeList(builder, {builder.compile(*guide)}));
}

} // namespace uikit
