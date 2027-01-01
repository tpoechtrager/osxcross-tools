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

#include "uikit/table-views.h"

#include <cmath>
#include <limits>

#include "uikit/cell-archives.h"
#include "uikit/colors.h"
#include "uikit/scroll-views.h"
#include "uikit/static-cells.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

const document::Choice Styles[] = {
    {"plain", 0}, {"grouped", 1}, {"insetGrouped", 2}, {nullptr, 0}};

// In the order of the styles.
const Background Backgrounds[] = {Background::PLAIN_TABLE,
                                  Background::GROUPED_TABLE,
                                  Background::INSET_GROUPED_TABLE};

const document::Choice SeparatorStyles[] = {{"default", 1},
                                            {"singleLine", 1},
                                            {"singleLineEtched", 2},
                                            {"none", 0},
                                            {nullptr, 0}};

void setHeight(document::Reader &reader, const char *attribute,
               double missing, const char *key, resources::Object &view) {
  const double height = reader.number(attribute, missing);
  if (std::fabs(height) > std::numeric_limits<float>::max())
    reader.refuse(attribute);
  else
    view.setNumber(key, static_cast<float>(height));
}

void setColor(document::Reader &reader, const char *name, const char *key,
              resources::Object &view, nib::Builder &builder) {
  if (const document::Node *color = reader.child("color", name))
    view.setObject(key, makeForegroundColor(*color, builder));
}

// The <refreshControl> of the table view controller whose view this is.
void setRefreshControl(const document::Node &view, resources::Object &object,
                       nib::Builder &builder) {
  const document::Node *controller = view.getParent();
  if (view.getKey() != "view" || !controller ||
      controller->getName() != "tableViewController")
    return;
  const document::Node *node =
      document::findChild(*controller, "refreshControl", "refreshControl");
  if (!node)
    return;
  if (resources::Object *control = builder.compile(*node)) {
    object.setObject("UIRefreshControl", control);
    getNote(view, builder).references.push_back(control);
  }
}

} // unnamed namespace

void fillRefreshControl(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder) {
  Usual usual;
  usual.margins = false;
  if (!reader.requireID() ||
      !setViewValues(reader, object, builder, usual))
    return;
  // The builder does not read it for an object that it is asked for.
  reader.expect("key", "refreshControl");
  // Only what Interface Builder writes was measured.
  reader.expect("enabled", "NO");
  reader.expect("contentHorizontalAlignment", "center");
  reader.expect("contentVerticalAlignment", "center");
  const nib::Rect *frame = builder.getPass().frames.find(reader.getNode());
  if (frame && (frame->x != 0 || frame->y != 0 || frame->width != 1000 ||
                frame->height != 1000))
    reader.refuseElement("with another frame is not supported");
  if (document::findChild(reader.getNode(), "color", "backgroundColor") ||
      document::findChild(reader.getNode(), "color", "tintColor"))
    reader.refuseElement("with a color is not supported");
  object.setBoolean("UIDisabled", true);
  object.setInteger("UIRefreshControlStyle", 2);
  // It gets the tint of the document, whatever its table view has.
  if (const document::Node *tint = getDocumentTint(builder.getPass())) {
    resources::Object *color = makeForegroundColor(*tint, builder);
    if (!isInheritedTint(*tint))
      object.setObject("UITintColor", color);
  }
}

void fillTableView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  Usual usual;
  usual.margins = false;
  const int64_t style = reader.choice("style", Styles, 0);
  usual.background = Backgrounds[style];
  if (!reader.requireID() ||
      !setViewValues(reader, object, builder, usual))
    return;
  setScrolling(reader, object, /*writesVerticalIndicator=*/false);
  // Without cells "prototypes" changes nothing.
  if (hasStaticCells(reader.getNode()))
    compileStaticSections(reader, builder);
  else if (reader.has("dataMode"))
    reader.expect("dataMode", "prototypes");
  // Interface Builder leaves an empty list of sections beside prototypes.
  if (!hasStaticCells(reader.getNode()))
    if (const document::Node *sections =
            document::findChild(reader.getNode(), "sections", ""))
      if (sections->getChildren().empty()) {
        document::Reader(*reader.child("sections", ""),
                         builder.getPass().problems);
        builder.leaveOut(*sections);
      }

  object.setInteger("UITableViewStyle", style);
  object.setInteger("UIStyle", style ? 1 : 0);
  // Without a separator, only the newest of the three keys says so.
  const int64_t separator =
      reader.choice("separatorStyle", SeparatorStyles, 1);
  if (separator) {
    object.setInteger("UISeparatorStyle", separator);
    object.setInteger("UISeparatorStyleIOS5AndLater", separator);
  }
  if (separator != 1)
    object.setInteger("UISeparatorStyleIOS9AndLater", separator);
  object.setBoolean("UIPrefetchingEnabled", true);

  setHeight(reader, "rowHeight", 44, "UIRowHeight", object);
  setHeight(reader, "sectionHeaderHeight", 22, "UISectionHeaderHeight",
            object);
  setHeight(reader, "sectionFooterHeight", 22, "UISectionFooterHeight",
            object);
  setHeight(reader, "estimatedRowHeight", 0, "UIEstimatedRowHeight", object);
  setHeight(reader, "estimatedSectionHeaderHeight", 0,
            "UIEstimatedSectionHeaderHeight", object);
  setHeight(reader, "estimatedSectionFooterHeight", 0,
            "UIEstimatedSectionFooterHeight", object);
  object.setNumber("UIFillerRowHeight", 0.0);
  object.setNumber("UISectionHeaderTopPadding", -1.0);

  if (!reader.flag("allowsSelection", true))
    object.setBoolean("UIAllowsSelection", false);
  if (reader.yes("allowsSelectionDuringEditing"))
    object.setBoolean("UIAllowsSelectionDuringEditing", true);
  if (reader.yes("allowsMultipleSelection"))
    object.setBoolean("UIAllowsMultipleSelection", true);
  if (reader.yes("allowsMultipleSelectionDuringEditing"))
    object.setBoolean("UIAllowsMultipleSelectionDuringEditing", true);
  object.setBoolean("UIInsetsContentViewsToSafeArea",
                    reader.flag("contentViewInsetsToSafeArea", true));
  setColor(reader, "separatorColor", "UISeparatorColor", object, builder);
  setColor(reader, "sectionIndexBackgroundColor",
           "UISectionIndexBackgroundColor", object, builder);
  setSeparatorInset(reader, object, builder);
  object.setInteger("UISeparatorInsetReference", 0);
  // Their NIBs are added when the views are compiled.
  if (builder.getNamed(getPrototypesName(reader.getNode())))
    if (const document::Node *list = reader.child("prototypes", ""))
      document::Reader(*list, builder.getPass().problems);

  setRefreshControl(reader.getNode(), object, builder);
  setSafeAreaContent(reader, object, builder);
}

} // namespace uikit
