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

// The safe area guide of a view. Declared in views.h.

#include "uikit/views.h"

#include <algorithm>

#include "uikit/cells.h"
#include "uikit/guides.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

// Whether 'node' is the view of a controller without <layoutGuides>. Apple's
// ibtool writes no guide for the safe area of such a view in a document
// without safe areas.
bool lacksLayoutGuides(const document::Node &node) {
  if (node.getKey() != "view" || !node.getParent())
    return false;
  for (const document::Node *child : node.getParent()->getChildren())
    if (child->getName() == "layoutGuides")
      return false;
  return true;
}

} // unnamed namespace

const document::Node *readSafeArea(document::Reader &reader,
                                   nib::Builder &builder) {
  const document::Node *guide = reader.child("viewLayoutGuide", "safeArea");
  if (!guide)
    return nullptr;
  document::Reader(*guide, builder.getPass().problems).requireID();
  // Apple's ibtool takes the guide of a <view> in a document without safe
  // areas as in one with them (measured: a view at the top and one inside,
  // used by constraints of the view or by none). Other views were not.
  const document::Node &node = reader.getNode();
  if (!builder.getPass().head.safeAreas &&
      (node.getName() != "view" || isContentView(node) ||
       lacksLayoutGuides(node)))
    reader.refuseElement("needs a safe area if and only if the document uses "
                         "safe areas");
  return guide;
}

void addSafeArea(const document::Node *guide, resources::Object &view,
                 const Content &content, Additions &additions,
                 nib::Builder &builder) {
  if (!guide)
    return;
  // A view lists its safe area only if one of its own constraints uses it.
  if (std::find(content.named.begin(), content.named.end(), guide) !=
      content.named.end())
    if (resources::Object *area = builder.findObject(*guide))
      view.setObject("UIViewLayoutGuides", makeList(builder, {area}));
  resources::Object *empty = makeEmptyGuide(builder);
  getNote(*guide, builder).listedAs = empty;
  additions.guides.push_back(empty);
}

void addUnusedSafeArea(const document::Node &node, resources::Object &view,
                       const Content &content, Additions &additions,
                       nib::Builder &builder) {
  if (!document::findChild(node, "viewLayoutGuide", "safeArea"))
    return;
  document::Reader reader(node, builder.getPass().problems);
  const document::Node *guide = readSafeArea(reader, builder);
  addSafeArea(guide, view, content, additions, builder);
}

} // namespace uikit
