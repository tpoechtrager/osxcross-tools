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

#include "uikit/collection-views.h"

#include <cmath>
#include <limits>

#include "uikit/cell-archives.h"
#include "uikit/scroll-views.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

const document::Choice DataModes[] = {
    {"prototypes", 0}, {"none", 1}, {nullptr, 0}};

const document::Choice ScrollDirections[] = {
    {"vertical", 0}, {"horizontal", 1}, {nullptr, 0}};

struct Size {
  double width = 0, height = 0;
};

// <size key="...">, which is 0 by 0 if it is not there.
Size readSize(document::Reader &reader, const char *key,
              nib::Builder &builder) {
  Size size;
  if (const document::Node *node = reader.child("size", key)) {
    document::Reader values(*node, builder.getPass().problems);
    size.width = values.number("width", 0);
    size.height = values.number("height", 0);
  }
  return size;
}

// A spacing of 10, the usual one of the class, is not written. Without the
// attribute it is 0. A storyboard compares in single precision and has no -0.
void setSpacing(document::Reader &reader, const char *attribute,
                const char *key, resources::Object &layout, bool storyboard) {
  double spacing = reader.number(attribute, 0);
  if (std::fabs(spacing) > std::numeric_limits<float>::max()) {
    reader.refuse(attribute);
    return;
  }
  if (storyboard)
    spacing = static_cast<float>(spacing) + 0.0f;
  if (spacing != 10)
    layout.setNumber(key, static_cast<float>(spacing));
}

} // unnamed namespace

void fillCollectionView(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder) {
  Usual usual;
  usual.margins = false;
  usual.background = Background::COLLECTION_VIEW;
  if (!reader.requireID() ||
      !setViewValues(reader, object, builder, usual))
    return;
  setScrolling(reader, object);
  // Unless it says "none", Apple's ibtool writes that there is no delegate of
  // its own for prototypes. An outlet of the delegate changes nothing there.
  if (reader.choice("dataMode", DataModes, 0) == 0)
    object.setObject("UIDelegate", nullptr);
  if (reader.yes("springLoaded"))
    object.setBoolean("UISpringLoaded", true);
  object.setBoolean("UIAllowsUserInitiatedMultipleSelection", true);
  object.setBoolean("UICollectionViewPrefetchingEnabled", true);
  // The editor writes an empty list without prototypes.
  if (const document::Node *cells = reader.child("cells", "")) {
    document::Reader(*cells, builder.getPass().problems);
    if (!cells->getChildren().empty() &&
        !builder.getNamed(getPrototypesName(reader.getNode())))
      reader.refuseElement("with prototype cells is not supported");
  }

  const document::Node *layout =
      reader.child("collectionViewFlowLayout", "collectionViewLayout");
  if (!layout)
    layout = reader.child("collectionViewLayout", "collectionViewLayout");
  resources::Object *compiled = layout ? builder.compile(*layout) : nullptr;
  if (!compiled) {
    reader.refuseElement("without a layout is not supported");
    return;
  }
  object.setObject("UICollectionLayout", compiled);
  // The walk takes the layout before everything else of the view.
  getNote(reader.getNode(), builder).references.push_back(compiled);

  setSafeAreaContent(reader, object, builder);
}

void fillFlowLayout(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  if (!reader.requireID())
    return;
  const bool storyboard = builder.getPass().head.storyboard;
  setSpacing(reader, "minimumLineSpacing", "UILineSpacing", object,
             storyboard);
  setSpacing(reader, "minimumInteritemSpacing", "UIInteritemSpacing", object,
             storyboard);
  if (reader.choice("scrollDirection", ScrollDirections, 0))
    object.setInteger("UIScrollDirection", 1);

  // 50 by 50 is the usual size of an item, which is not written.
  const Size item = readSize(reader, "itemSize", builder);
  if (item.width != 50 || item.height != 50)
    object.setData("UIItemSize", packDoubles({item.width, item.height}));
  const Size header = readSize(reader, "headerReferenceSize", builder);
  if (header.width != 0 || header.height != 0)
    object.setData("UIHeaderReferenceSize",
                   packDoubles({header.width, header.height}));
  const Size footer = readSize(reader, "footerReferenceSize", builder);
  if (footer.width != 0 || footer.height != 0)
    object.setData("UIFooterReferenceSize",
                   packDoubles({footer.width, footer.height}));
  Inset inset;
  if (readInset(reader, "sectionInset", builder, inset) &&
      (inset.left != 0 || inset.top != 0 || inset.right != 0 ||
       inset.bottom != 0))
    object.setData("UISectionInset",
                   packDoubles({inset.top, inset.left, inset.bottom,
                                inset.right}));
}

void fillCustomLayout(document::Reader &reader, resources::Object &,
                      nib::Builder &) {
  // Only layouts of a custom class are written like this.
  if (reader.requireID() && !reader.has("customClass"))
    reader.refuseElement("without a custom class is not supported");
}

} // namespace uikit
