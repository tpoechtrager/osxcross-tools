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


#include "uikit/cells.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <string>
#include <utility>

#include "document/reader.h"
#include "uikit/colors.h"
#include "uikit/constraints.h"
#include "uikit/guides.h"
#include "uikit/size-classes.h"
#include "uikit/variations.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

const document::Choice SelectionStyles[] = {
    {"none", 0}, {"blue", 1}, {"gray", 2}, {"default", 3}, {nullptr, 0}};

const document::Choice AccessoryTypes[] = {{"disclosureIndicator", 1},
                                           {"detailDisclosureButton", 2},
                                           {"checkmark", 3},
                                           {"detailButton", 4},
                                           {nullptr, 0}};

const document::Choice FocusStyles[] = {{"custom", 1}, {nullptr, 0}};

const document::Choice CellStyles[] = {{"IBUITableViewCellStyleDefault", 0},
                                       {"IBUITableViewCellStyleValue1", 1},
                                       {"IBUITableViewCellStyleValue2", 2},
                                       {"IBUITableViewCellStyleSubtitle", 3},
                                       {nullptr, 0}};

// The attributes of a cell that name its built-in labels. With both, Apple's
// ibtool lists the detail label first.
const char *const LabelAttributes[] = {"detailTextLabel", "textLabel"};

// Whether 'owner' has constraints for Apple's ibtool, which counts
// placeholders although they have no object. One that a view below takes does
// not count.
bool hasConstraints(const document::Node &owner, nib::Builder &builder) {
  for (const document::Node *list : owner.getChildren())
    if (list->getName() == "constraints")
      for (const document::Node *constraint : list->getChildren())
        if (constraint->getName() == "constraint" &&
            !getNote(*constraint, builder).moved)
          return true;
  return false;
}

resources::Object *makeBox(nib::Builder &builder, const char *className,
                           double x, double y, double width, double height) {
  resources::Object *view =
      builder.getGraph().make(className, className);
  view->setData("UIBounds", packDoubles({0, 0, width, height}));
  view->setData("UICenter", packDoubles({x, y}));
  setDrawing(*view);
  setClosing(*view);
  return view;
}

// The view behind a cell that has a selection style of before iOS 14 and no
// background color, with its UIBackgroundConfiguration.
resources::Object *makeBackgroundView(nib::Builder &builder,
                                      resources::Object &color, double width,
                                      double height) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *view = makeBox(builder, "_UISystemBackgroundView",
                                    width / 2, height / 2, width, height);
  resources::Object *settings =
      graph.make("UIBackgroundConfiguration", "UIBackgroundConfiguration");
  const auto setDefault = [settings](const std::string &key) {
    settings->setBoolean("hasCustomized-" + key, false);
  };
  settings->setObject("customView", nullptr);
  setDefault("customView");
  settings->setNumber("cornerRadius", 0.0);
  setDefault("cornerRadius");
  settings->setInteger("maskedCorners", 15);
  setDefault("maskedCorners");
  settings->setObject("backgroundColor", &color);
  setDefault("backgroundColor");
  settings->setInteger("backgroundColorTransformerIdentifier", 0);
  setDefault("backgroundColorTransformerIdentifier");
  settings->setObject("visualEffect", nullptr);
  setDefault("visualEffect");
  settings->setObject("visualEffectGroupName", nullptr);
  setDefault("visualEffectGroupName");
  settings->setInteger("visualEffectblurClippingMode", 0);
  settings->setObject("image", nullptr);
  setDefault("image");
  settings->setInteger("imageContentMode", 0);
  setDefault("imageContentMode");
  settings->setObject("backgroundInsets",
                      graph.text("NSString", "{0, 0, 0, 0}"));
  setDefault("backgroundInsets");
  settings->setInteger("edgesAddingLayoutMarginsToBackgroundInsets", 0);
  setDefault("edgesAddingLayoutMarginsToBackgroundInsets");
  settings->setObject("strokeColor",
                      makeGrayColor("clearColor", 0, 0, builder));
  setDefault("strokeColor");
  settings->setInteger("strokeColorTransformerIdentifier", 0);
  setDefault("strokeColorTransformerIdentifier");
  settings->setNumber("strokeWidth", 0.0);
  setDefault("strokeWidth");
  settings->setNumber("strokeOutset", 0.0);
  setDefault("strokeOutset");
  settings->setInteger("strokeLocation", 0);
  settings->setInteger("defaultStyle", 1);
  settings->setInteger("defaultStyle_v2", 11);
  view->setObject("configurationAPI", settings);
  return view;
}

void setReuseIdentifier(document::Reader &reader, resources::Object &view,
                        nib::Builder &builder) {
  if (reader.has("reuseIdentifier"))
    view.setObject("UIReuseIdentifier",
                   builder.getGraph().text(
                       "NSString", reader.text("reuseIdentifier", "")));
}

void setCellAttributes(document::Reader &reader, resources::Object &cell,
                       nib::Builder &builder) {
  setReuseIdentifier(reader, cell, builder);
  if (reader.yes("showsReorderControl"))
    cell.setBoolean("UIShowsReorderControl", true);
  // Apple's ibtool writes no key for the default style.
  if (const int64_t style = reader.choice("style", CellStyles, 0))
    cell.setInteger("UITableViewCellStyle", style);
  if (const int64_t level = reader.integer("indentationLevel", 0))
    cell.setInteger("UIIndentationLevel", level);
  if (const int64_t type =
          reader.choice("accessoryType", AccessoryTypes, 0))
    cell.setInteger("UIAccessoryType", type);
  if (const int64_t type =
          reader.choice("editingAccessoryType", AccessoryTypes, 0))
    cell.setInteger("UIEditingAccessoryType", type);
  const double width = reader.number("indentationWidth", 10);
  if (std::fabs(width) > std::numeric_limits<float>::max())
    reader.refuse("indentationWidth");
  else
    cell.setNumber("UIIndentationWidth", static_cast<float>(width));
  if (const int64_t style = reader.choice("focusStyle", FocusStyles, 0))
    cell.setInteger("UIFocusStyle", style);
  // None of these changes the NIB.
  reader.flag("shouldIndentWhileEditing", true);
  reader.flag("hidesAccessoryWhenEditing", true);
  // Of a static cell the row has the height, which makeRow() reads.
  const document::Node *list = reader.getNode().getParent();
  if (!list || list->getName() != "cells" || !list->getParent() ||
      list->getParent()->getName() != "tableViewSection")
    reader.number("rowHeight", 0);
}

// The labels that the attributes of LabelAttributes name, or null. Apple's
// ibtool drops a label that is not directly in the content view, and crashes
// for one that both name, so that is refused.
void readCellLabels(document::Reader &reader,
                    const document::Node *(&labels)[2],
                    nib::Builder &builder) {
  for (size_t i = 0; i < 2; ++i) {
    labels[i] = reader.reference(LabelAttributes[i]);
    if (labels[i] && (!isCellLabel(*labels[i], builder) ||
                      labels[i]->getParent()->getParent()->getParent() !=
                          &reader.getNode() ||
                      (i == 1 && labels[1] == labels[0])))
      reader.refuse(LabelAttributes[i]);
  }
}

} // unnamed namespace

size_t getLabelRank(const document::Node &cell, const document::Node &view,
                    nib::Builder &builder) {
  Note &note = getNote(cell, builder);
  if (!note.hasLabelIds) {
    for (size_t i = 0; i < 2; ++i)
      note.labelIds[i] = document::findValue(cell, LabelAttributes[i]);
    note.hasLabelIds = true;
  }
  for (size_t i = 0; i < 2; ++i)
    if (note.labelIds[i] && *note.labelIds[i] == view.getID())
      return i;
  return 2;
}

bool isCellLabel(const document::Node &node, nib::Builder &builder) {
  if (node.getName() != "label" || node.getID().empty())
    return false;
  const document::Node *list = node.getParent();
  if (!list || list->getName() != "subviews")
    return false;
  const document::Node *content = list->getParent();
  if (!content || content->getName() != "tableViewCellContentView" ||
      !content->getParent() ||
      content->getParent()->getName() != "tableViewCell")
    return false;
  return getLabelRank(*content->getParent(), node, builder) < 2;
}

const document::Node &getConstrainedView(const document::Node &node) {
  if (node.getName() == "collectionViewCell")
    for (const document::Node *child : node.getChildren())
      if (child->getName() == "view" && child->getKey() == "contentView")
        return *child;
  return node;
}

bool isContentView(const document::Node &node) {
  const std::string &name = node.getName();
  if (name == "view")
    return node.getKey() == "contentView" && node.getParent() &&
           node.getParent()->getName() == "collectionViewCell";
  return name == "tableViewCellContentView" ||
         name == "collectionViewCellContentView";
}

void fillTableViewCell(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  const int64_t selection =
      reader.choice("selectionStyle", SelectionStyles, 1);
  if (!setViewValues(reader, object, builder, Usual()))
    return;
  setCellAttributes(reader, object, builder);
  if (selection != 3)
    object.setInteger("UISelectionStyle", selection);
  const double inset = setSeparatorInset(reader, object, builder);
  const nib::Rect &frame = *builder.getPass().frames.find(node);

  resources::Object *background = nullptr;
  const document::Node *color = nullptr;
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "color" && child->getKey() == "backgroundColor")
      color = child;
  if (color) {
    object.setBoolean("UITableCellBackgroundColorSet", true);
  } else if (selection != 3) {
    resources::Object *white = makeGrayColor("tableCellPlainBackgroundColor",
                                             1, 1, builder);
    object.setObject("UIBackgroundColor", white);
    object.setBoolean("UIDidEncodeCompatibilityBackgroundColor", true);
    background =
        makeBackgroundView(builder, *white, frame.width, frame.height);
  }
  object.setObject("UISystemBackgroundView", background);
  object.setObject("UIContentConfigurationView", nullptr);

  const document::Node *content =
      reader.child("tableViewCellContentView", "contentView");
  resources::Object *view = content ? builder.compile(*content) : nullptr;
  if (!view) {
    reader.refuseElement("without a content view is not supported");
    return;
  }
  // The separator of a cell that is narrower than 'left' has a negative width.
  const double left = 8 + inset;
  const double middle = (frame.width + left) / 2, length = frame.width - left;
  if (!std::isfinite(middle) || !std::isfinite(length))
    reader.refuseElement("with a frame or an inset this large is not "
                         "supported");
  Note &note = getNote(node, builder);
  note.references.push_back(view);
  const document::Node *labels[2];
  readCellLabels(reader, labels, builder);
  resources::Object *texts[2] = {nullptr, nullptr};
  for (size_t i = 0; i < 2; ++i) {
    if (!labels[i])
      continue;
    texts[i] = builder.findObject(*labels[i]);
    // Neither is measured.
    if (isUninstalled(*labels[i], builder) ||
        !findChildren(node, "viewLayoutGuide").empty())
      reader.refuse(LabelAttributes[i]);
    if (texts[i])
      note.references.push_back(texts[i]);
  }
  // A safe area of the cell is listed as a guide without a view. Constraints to
  // it were not measured; Apple's ibtool drops one of the content view.
  if (const document::Node *guide =
          reader.child("viewLayoutGuide", "safeArea")) {
    document::Reader(*guide, builder.getPass().problems).requireID();
    note.references.push_back(makeEmptyGuide(builder));
    getNote(*guide, builder).listedAs = note.references.back();
  }
  // The walk takes the subviews of the content view and then the constraints of
  // the cell, both before the constraints of the content view.
  const Note &inside = getNote(*content, builder);
  note.references.insert(note.references.end(), inside.children.begin(),
                         inside.children.end());
  std::vector<const document::Node *> named;
  const std::vector<resources::Object *> constraints =
      makeConstraints(node, builder, named);
  note.references.insert(note.references.end(), constraints.begin(),
                         constraints.end());
  for (const document::Node *item : named)
    if (item->getName() == "viewLayoutGuide")
      reader.refuseElement("with a constraint to a guide is not supported");
  const std::vector<resources::Object *> installed =
      getInstalled(constraints, node, "constraints", builder);
  if (!installed.empty())
    object.setObject("UIViewAutolayoutConstraints",
                     makeList(builder, installed));

  object.setObject("UIContentView", view);
  object.setObject("UITextLabel", texts[1]);
  object.setObject("UIDetailTextLabel", texts[0]);
  object.setObject("UIImageView", nullptr);
  object.setObject(
      "UISubviews",
      makeList(builder,
               {view, makeBox(builder, "_UITableViewCellSeparatorView",
                              middle, frame.height - 0.5, length, 1)}));
}

void fillCollectionViewCell(document::Reader &reader,
                            resources::Object &object, nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  if (!setViewValues(reader, object, builder, Usual()))
    return;
  setReuseIdentifier(reader, object, builder);
  // The size of the cell in the layout of the editor changes nothing.
  if (const document::Node *custom = reader.child("size", "customSize")) {
    document::Reader size(*custom, builder.getPass().problems);
    size.number("width", 0);
    size.number("height", 0);
  }

  // With an id the content view has its constraints, without one the cell.
  const document::Node *content =
      reader.child("collectionViewCellContentView", "contentView");
  const bool anonymous = !content;
  if (anonymous)
    content = reader.child("view", "contentView");
  resources::Object *view = content ? builder.compile(*content) : nullptr;
  if (!view) {
    reader.refuseElement("without a content view is not supported");
    return;
  }

  resources::Object *empty = nullptr;
  const document::Node *guide = reader.child("viewLayoutGuide", "safeArea");
  if (guide) {
    document::Reader(*guide, builder.getPass().problems).requireID();
    empty = makeEmptyGuide(builder);
    getNote(*guide, builder).listedAs = empty;
  }

  Note &note = getNote(node, builder);
  Note &inside = getNote(*content, builder);
  bool constrained = inside.constrained;
  if (!anonymous) {
    note.references.push_back(view);
    if (empty)
      note.references.push_back(empty);
  } else {
    // The content view has what the document gives the cell.
    Content all;
    all.children = inside.children;
    all.constraintOwner = &node;
    all.constraints =
        makeConstraints(*content, builder, all.named, &node);
    Additions additions;
    // Apple's ibtool leaves the safe area out of an empty content view that no
    // constraint names it in.
    if (guide && (!inside.children.empty() ||
                  std::find(all.named.begin(), all.named.end(), guide) !=
                      all.named.end()))
      if (resources::Object *area = builder.compile(*guide)) {
        view->setObject("UIViewLayoutGuides", makeList(builder, {area}));
        additions.guides.push_back(area);
      }
    constrained = hasConstraints(node, builder);
    setContent(*content, *view, all, additions, builder);
    // The walk takes them from the cell, the constraints last.
    if (empty)
      note.references.push_back(empty);
    note.references.insert(note.references.end(), all.children.begin(),
                           all.children.end());
    note.references.insert(note.references.end(), all.constraints.begin(),
                           all.constraints.end());
  }

  // Apple's ibtool constrains the content view from iOS 17 on. Before that it
  // does so for one with constraints, but not for systems before 12.3. In a
  // prototype it does neither for one without constraints.
  const target::Target &target = builder.getPass().target;
  // There it writes two NIBs as for iOS 12.0, which is not supported.
  if (constrained && target.deployment >= target::Version(12, 3) &&
      target.deployment < target::Version(13, 0))
    reader.refuseElement("with constraints is not supported for iOS 12.3 to "
                         "12.x");
  if ((!builder.isPrototype() || constrained) &&
      (target.deployment >= target::Version(17, 0) ||
       (constrained && target.runtime >= target::Version(12, 3)))) {
    view->setBoolean("UIViewDoesNotTranslateAutoresizingMaskIntoConstraints",
                     true);
    std::vector<resources::Object *> constraints;
    // Leading, trailing, top and bottom.
    for (const shared::Attribute attribute :
         {shared::LEADING, shared::TRAILING, shared::TOP, shared::BOTTOM}) {
      resources::Object *constraint = makeConstraintObject(
          makeEqual(object, view, attribute), true, "NSLayoutConstraint",
          builder);
      constraint->setObject(
          "NSLayoutIdentifier",
          builder.getGraph().text("NSString", "UIIBSystemGenerated"));
      constraints.push_back(constraint);
    }
    object.setObject("UIViewAutolayoutConstraints",
                     makeList(builder, constraints));
  }
  object.setObject("UISubviews", makeList(builder, {view}));
  object.setObject("UISystemBackgroundView", nullptr);
  object.setObject("UIContentConfigurationView", nullptr);
  object.setObject("UIContentView", view);
}

void fillReusableView(document::Reader &reader, resources::Object &object,
                      nib::Builder &builder) {
  setReuseIdentifier(reader, object, builder);
  fillView(reader, object, builder);
  // Which dictionary of the collection view has it.
  if (builder.isPrototype())
    reader.text("key", "");
  // In a prototype, Apple's ibtool lists an empty guide for one that has no
  // safe area although the document uses safe areas.
  const document::Node &node = reader.getNode();
  if (!builder.isPrototype() || !builder.getPass().head.safeAreas ||
      !findChildren(node, "viewLayoutGuide").empty())
    return;
  Note &note = getNote(node, builder);
  note.references.insert(note.references.begin(), makeEmptyGuide(builder));
}

void fillAnonymousContentView(document::Reader &reader,
                              resources::Object &object,
                              nib::Builder &builder) {
  // Neither is measured.
  if (!reader.getNode().getID().empty() || reader.has("customClass")) {
    reader.refuseElement("of a cell with an id or a custom class is not "
                         "supported");
    return;
  }
  // A content view without a frame has one of 1000 by 1000 (compile.cpp).
  setGeometry(reader, object,
              *builder.getPass().frames.find(reader.getNode()));
  setDrawing(object);
  setAutoresizingMask(reader, object, builder, /*untranslated=*/false);
  setClosing(object);
  // Apple's ibtool does not take these from the document.
  for (const char *attribute :
       {"opaque", "clipsSubviews", "multipleTouchEnabled",
        "insetsLayoutMarginsFromSafeArea"})
    reader.flag(attribute, false);
  reader.choice("contentMode", ContentModes, 0);
  // Apple's ibtool drops these: the NIB has nothing that is about this view,
  // and makeConnections() and makeAccessibility() pass it by.
  for (const auto &dropped :
       {std::make_pair("accessibility", "accessibilityConfiguration"),
        std::make_pair("connections", ""),
        std::make_pair("userDefinedRuntimeAttributes", "")})
    if (const document::Node *child =
            reader.child(dropped.first, dropped.second))
      document::Reader(*child, builder.getPass().problems).skip();
  Note &note = getNote(reader.getNode(), builder);
  note.unlisted = true;
  note.hasMargins = true;
  note.top = note.left = note.bottom = note.right = 8;
  note.children = compileSubviews(reader, builder);
}

void fillContentView(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  // The id of the cell, which is the element around it.
  const document::Node *cell = reader.reference("tableViewCell");
  if (cell && cell != node.getParent())
    reader.refuse("tableViewCell");
  // Not measured for a content view.
  if (reader.has("translatesAutoresizingMaskIntoConstraints"))
    reader.refuse("translatesAutoresizingMaskIntoConstraints");
  // Apple's ibtool writes its texts in another way.
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "accessibility")
      reader.refuseElement("with accessibility values is not supported");
  if (!setViewValues(reader, object, builder, Usual()))
    return;
  Content content = compileContent(reader, builder);
  // Apple's ibtool puts the built-in labels of a cell before the other
  // subviews, in the order of the document.
  std::set<const resources::Object *> labels;
  for (const document::Node *list : findChildren(node, "subviews"))
    for (const document::Node *child : list->getChildren())
      if (isCellLabel(*child, builder))
        labels.insert(builder.findObject(*child));
  std::stable_partition(content.children.begin(), content.children.end(),
                        [&](const resources::Object *view) {
                          return labels.count(view) != 0;
                        });
  setContent(node, object, content, Additions(), builder);
  Note &note = getNote(node, builder);
  note.children = content.children;
  note.constrained = hasConstraints(node, builder);
}

} // namespace uikit
