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

#include "nib/custom-class.h"
#include "shared/values.h"
#include "target/class-names.h"

#include "uikit/cells.h"
#include "uikit/colors.h"
#include "uikit/constraints.h"
#include "uikit/guides.h"
#include "uikit/size-classes.h"
#include "uikit/visual-effects.h"
#include "uikit/walk.h"

namespace uikit {

const char *const TraitStoragesName = "traitStorages";

namespace {

bool isAtTop(const document::Node &view) {
  return view.getParent() && view.getParent()->getName() == "objects";
}

// Where 'key' stands in the archives of this class is not known if no rule
// has it. Refuses 'attribute' then.
bool takes(document::Reader &reader, const resources::Object &view,
           const char *key, const char *attribute) {
  for (const resources::KeyRule &rule : view.getRule()->keys)
    if (rule.name == key)
      return true;
  reader.refuse(attribute);
  return false;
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

const document::Choice Semantics[] = {
    {"unspecified", 0},      {"playback", 1},
    {"spatial", 2},          {"forceLeftToRight", 3},
    {"forceRightToLeft", 4}, {nullptr, 0}};

void setPriorities(document::Reader &reader, resources::Object &view,
                   nib::Builder &builder, const char *horizontal,
                   const char *vertical, int64_t missing, int64_t usualH,
                   int64_t usualV, const char *key) {
  const int64_t h = reader.integer(horizontal, missing);
  const int64_t v = reader.integer(vertical, missing);
  if (h < 1 || h > 1000)
    reader.refuse(horizontal);
  if (v < 1 || v > 1000)
    reader.refuse(vertical);
  if (h != usualH || v != usualV)
    view.setObject(key, builder.getGraph().text(
                            "NSString", "{" + std::to_string(h) + ", " +
                                            std::to_string(v) + "}"));
}

// The margins that constraints count with, measured with ibtool 27.3:
// 8, and 0 for a stack view. Neither the margins of the superview nor the safe
// area change them. A readable content width makes those of a view wider than
// 680 points larger.
void setUsualMargins(const document::Node &node, nib::Builder &builder,
                     bool readable, const document::Node *directional,
                     Note &note) {
  static const char *const Measured[] = {
      "activityIndicatorView",
      "button",
      "collectionReusableView",
      "imageView",
      "label",
      "progressView",
      "scrollView",
      "slider",
      "stackView",
      "switch",
      "tableView",
      "tableViewCellContentView",
      "textField",
      "textView",
      "view",
      "visualEffectView"};
  bool measured = isContentView(node);
  for (const char *name : Measured)
    measured = measured || node.getName() == name;
  const nib::Rect *frame = builder.getPass().frames.find(node);
  note.hasMargins = measured && !directional &&
                    (!readable || (frame && frame->width <= 680));
  note.top = note.left = note.bottom = note.right =
      node.getName() == "stackView" ? 0 : 8;
}

// <edgeInsets key="layoutMargins"> or its directional form, and the margins
// that constraints count with.
void setMargins(document::Reader &reader, resources::Object &view,
                nib::Builder &builder, bool supported) {
  Note &note = getNote(reader.getNode(), builder);
  const bool preserves = reader.yes("preservesSuperviewLayoutMargins");
  if (preserves && takes(reader, view, "UIViewPreservesSuperviewMargins",
                         "preservesSuperviewLayoutMargins")) {
    view.setBoolean("UIViewPreservesSuperviewMargins", true);
    view.setInteger("UIViewPreservesSpecificSuperviewMargins", 15);
  }
  const bool readable = reader.yes("layoutMarginsFollowReadableWidth");
  if (readable)
    view.setBoolean("UIViewLayoutMarginsFollowReadableWidth", true);
  if (!reader.flag("insetsLayoutMarginsFromSafeArea", true))
    view.setInteger("UIViewInsetsLayoutMarginsFromSafeArea", 0);

  const document::Node *plain = reader.child("edgeInsets", "layoutMargins");
  const document::Node *directional = reader.child(
      "directionalEdgeInsets", "directionalLayoutMargins");
  if (plain && directional)
    reader.refuseElement("with both kinds of layout margins is not "
                         "supported");
  setUsualMargins(reader.getNode(), builder, readable, directional, note);
  const document::Node *insets = plain ? plain : directional;
  if (!supported && (insets || preserves || readable))
    reader.refuseElement("with layout margins is not supported");
  if (!insets)
    return;
  document::Reader values(*insets, builder.getPass().problems);
  note.top = values.number("top", 0);
  note.left = values.number(plain ? "left" : "leading", 0);
  note.bottom = values.number("bottom", 0);
  note.right = values.number(plain ? "right" : "trailing", 0);
  view.setData("UIViewLayoutMargins",
               packDoubles({note.top, note.left, note.bottom, note.right}));
  if (directional)
    view.setBoolean("UIViewLayoutMarginsAreDirectional", true);
}

void setFlags(document::Reader &reader, resources::Object &view,
              const Usual &usual) {
  view.setBoolean("UIDeepDrawRect", true);
  if (reader.flag("opaque", true) && usual.opaque &&
      takes(reader, view, "UIOpaque", "opaque"))
    view.setBoolean("UIOpaque", true);
  if (reader.flag("autoresizesSubviews", true))
    view.setBoolean("UIAutoresizeSubviews", true);
  if (reader.flag("hidden", false) && usual.writesHidden &&
      takes(reader, view, "UIHidden", "hidden"))
    view.setBoolean("UIHidden", true);
  if (reader.flag("clipsSubviews", false) && usual.clips &&
      takes(reader, view, "UIClipsToBounds", "clipsSubviews"))
    view.setBoolean("UIClipsToBounds", true);
  if (!reader.flag("userInteractionEnabled", true) &&
      takes(reader, view, "UIUserInteractionDisabled",
            "userInteractionEnabled"))
    view.setBoolean("UIUserInteractionDisabled", true);
  if (reader.flag("multipleTouchEnabled", false) &&
      takes(reader, view, "UIMultipleTouchEnabled", "multipleTouchEnabled"))
    view.setBoolean("UIMultipleTouchEnabled", true);
  if (!reader.flag("clearsContextBeforeDrawing", true) &&
      takes(reader, view, "UIClearsContextBeforeDrawing",
            "clearsContextBeforeDrawing"))
    view.setBoolean("UIClearsContextBeforeDrawing", false);

  const double alpha = reader.number("alpha", 1);
  if (!(alpha >= 0 && alpha <= 1))
    reader.refuse("alpha");
  else if (alpha != 1 && takes(reader, view, "UIAlpha", "alpha"))
    view.setNumber("UIAlpha", static_cast<float>(alpha));
  const int64_t tag = reader.integer("tag", 0);
  if (tag != 0 && takes(reader, view, "UITag", "tag"))
    view.setInteger("UITag", tag);
  if (const int64_t mode = reader.choice("contentMode", ContentModes, 0))
    view.setInteger("UIContentMode", mode);
  view.setInteger("UIViewSemanticContentAttribute",
                  reader.choice("semanticContentAttribute", Semantics, 0));
  view.setObject("UIViewLargeContentStoredProperties", nullptr);
}

void setColors(document::Reader &reader, resources::Object &view,
               nib::Builder &builder, const Usual &usual) {
  const document::Node *node = reader.child("color", "tintColor");
  if (!node)
    node = getRootTint(reader.getNode(), builder.getPass());
  if (node) {
    resources::Object *color = makeForegroundColor(*node, builder);
    bool known = false;
    for (const resources::KeyRule &rule : view.getRule()->keys)
      known |= rule.name == "UITintColor";
    if (known && isInheritedTint(*node)) {
      // The color is checked, and nothing is written.
    } else if (known) {
      view.setObject("UITintColor", color);
      if (usual.tintKey)
        view.setObject(usual.tintKey, color);
    } else
      document::Reader(*node, builder.getPass().problems)
          .refuseElement("is not supported for this view");
  }
  node = reader.child("color", "backgroundColor");
  if (!node) {
    if (resources::Object *color =
            makeDefaultBackground(usual.background, builder))
      view.setObject("UIBackgroundColor", color);
    return;
  }
  const Color color = makeColor(*node, builder, usual.background);
  view.setObject("UIBackgroundColor", color.object);
  if (!color.object || color.kind != Color::NAMED ||
      builder.getPass().target.runtime >= target::Version(13, 0))
    return;
  const document::Node *parent = reader.getNode().getParent();
  if (parent && parent->getName() == "viewController")
    addTraitStorage(view, *color.object, builder);
  else
    builder.getPass().problems.add(
        *node, "A named color before iOS 13.0 is only supported in the view "
               "of a controller.");
}

} // unnamed namespace

const document::Choice ContentModes[] = {
    {"scaleToFill", 0},     {"scaleAspectFit", 1},
    {"scaleAspectFill", 2}, {"redraw", 3},
    {"center", 4},          {"top", 5},
    {"left", 7},            {"right", 8},
    {"TopLeft", 9},         {nullptr, 0}};

void setGeometry(document::Reader &reader, resources::Object &view,
                 const nib::Rect &rect) {
  const double x = rect.x + rect.width / 2, y = rect.y + rect.height / 2;
  if (!std::isfinite(x) || !std::isfinite(y))
    reader.refuseElement("with a frame this large is not supported");
  const bool flat = rect.width == 0 && rect.height == 0;
  // For a frame of zeros, Apple's ibtool makes up one of 1000 by 1000. A view
  // at the top without a size was not measured.
  if (flat && ((rect.x == 0 && rect.y == 0) || isAtTop(reader.getNode())))
    reader.refuseElement("without a size is not supported");
  if (!flat)
    view.setData("UIBounds", packDoubles({0, 0, rect.width, rect.height}));
  if (x != 0 || y != 0)
    view.setData("UICenter", packDoubles({x, y}));
}

void setAutoresizingMask(document::Reader &reader, resources::Object &view,
                         nib::Builder &builder, bool untranslated) {
  unsigned bits = 36;
  if (const document::Node *mask =
          reader.child("autoresizingMask", "autoresizingMask")) {
    document::Reader flags(*mask, builder.getPass().problems);
    bits = shared::readAutoresizingBits(flags);
  }
  // Apple's ibtool drops it for a view at the top that does not translate it,
  // and in a storyboard for every view that says so.
  if (untranslated &&
      (builder.getPass().head.storyboard || isAtTop(reader.getNode())))
    bits = 36;
  if (bits)
    view.setInteger("UIAutoresizingMask", bits);
}

void setDrawing(resources::Object &view, bool hidden) {
  view.setBoolean("UIDeepDrawRect", true);
  view.setBoolean("UIOpaque", true);
  if (hidden)
    view.setBoolean("UIHidden", true);
  view.setBoolean("UIAutoresizeSubviews", true);
}

void setClosing(resources::Object &view) {
  view.setInteger("UIViewSemanticContentAttribute", 0);
  view.setObject("UIViewLargeContentStoredProperties", nullptr);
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

bool setViewValues(document::Reader &reader, resources::Object &view,
                   nib::Builder &builder, const Usual &usual) {
  const nib::Rect *rect = builder.getPass().frames.find(reader.getNode());
  if (!rect) {
    reader.refuseElement("without a frame is not supported");
    return false;
  }
  nib::Rect placed = *rect;
  if (placed.height < usual.minimumHeight) {
    // Not measured without a height at all.
    if (!(placed.height > 0))
      reader.refuseElement("without a height is not supported");
    placed.height = usual.minimumHeight;
  }
  setGeometry(reader, view, placed);
  setFlags(reader, view, usual);
  // What only the editor shows.
  reader.yes("fixedFrame");
  reader.yes("ambiguous");
  reader.yes("misplaced");
  for (const char *attribute :
       {"placeholderIntrinsicWidth", "placeholderIntrinsicHeight"})
    if (reader.has(attribute) && reader.text(attribute, "") != "infinite")
      reader.number(attribute, 0);
  const bool translates =
      reader.flag("translatesAutoresizingMaskIntoConstraints", true);
  // Whether the view says that it does not translate its mask. At the top it
  // always does. Below that, only if a constraint is about it: without one,
  // Apple's ibtool leaves the key out for a fixed frame and for a view in a
  // plain view.
  const bool untranslated =
      !translates &&
      (isAtTop(reader.getNode()) || builder.isConstrained(reader.getNode()));
  setAutoresizingMask(reader, view, builder, untranslated);
  if (untranslated)
    view.setBoolean("UIViewDoesNotTranslateAutoresizingMaskIntoConstraints",
                    true);
  setMargins(reader, view, builder, usual.margins);
  setPriorities(reader, view, builder, "horizontalHuggingPriority",
                "verticalHuggingPriority", 250, usual.horizontalHugging,
                usual.verticalHugging, "UIViewContentHuggingPriority");
  setPriorities(reader, view, builder,
                "horizontalCompressionResistancePriority",
                "verticalCompressionResistancePriority", 750, 750, 750,
                "UIViewContentCompressionResistancePriority");
  const std::string identifier = reader.text("restorationIdentifier", "");
  // Apple's ibtool refuses the same identifier twice in a hierarchy.
  if (!identifier.empty() &&
      builder.getNamed("restorationIdentifier " + identifier))
    reader.refuse("restorationIdentifier");
  else if (!identifier.empty() &&
           takes(reader, view, "UIRestorationIdentifier",
                 "restorationIdentifier"))
    view.setObject("UIRestorationIdentifier",
                   builder.getNamed("restorationIdentifier " + identifier) =
                       builder.getGraph().text("NSString", identifier));
  setColors(reader, view, builder, usual);
  // An empty list changes nothing. What is in one is refused as not read.
  if (const document::Node *list = reader.child("gestureRecognizers", ""))
    document::Reader(*list, builder.getPass().problems);
  return true;
}

std::vector<resources::Object *> compileSubviews(document::Reader &reader,
                                                nib::Builder &builder) {
  std::vector<resources::Object *> children;
  const document::Node *list = reader.child("subviews", "");
  if (!list)
    return children;
  document::Reader all(*list, builder.getPass().problems);
  for (const document::Node *child : list->getChildren())
    if (resources::Object *object = builder.compile(*child))
      children.push_back(object);
  return children;
}

Content compileContent(document::Reader &reader, nib::Builder &builder) {
  Content content;
  content.children = compileSubviews(reader, builder);
  content.constraints =
      makeConstraints(reader.getNode(), builder, content.named);
  return content;
}

const document::Node *readSafeArea(document::Reader &reader,
                                   nib::Builder &builder) {
  const document::Node *guide = reader.child("viewLayoutGuide", "safeArea");
  if (!guide)
    return nullptr;
  document::Reader(*guide, builder.getPass().problems).requireID();
  if (!builder.getPass().head.safeAreas)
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

void setContent(const document::Node &node, resources::Object &view,
                const Content &content, const Additions &additions,
                nib::Builder &builder) {
  Note &note = getNote(node, builder);
  for (const std::vector<resources::Object *> *list :
       {&additions.guides, &content.constraints, &additions.supports,
        &content.children})
    note.references.insert(note.references.end(), list->begin(), list->end());

  std::vector<resources::Object *> constraints = additions.supportConstraints;
  const std::vector<resources::Object *> installed =
      getInstalled(content.constraints,
                   content.constraintOwner ? *content.constraintOwner : node,
                   "constraints", builder);
  constraints.insert(constraints.end(), installed.begin(), installed.end());
  if (!constraints.empty())
    view.setObject("UIViewAutolayoutConstraints",
                   makeList(builder, constraints));
  std::vector<resources::Object *> views =
      getInstalled(content.children, node, "subviews", builder);
  views.insert(views.end(), additions.supports.begin(),
               additions.supports.end());
  if (!views.empty())
    view.setObject("UISubviews", makeList(builder, views));
}

void setSafeAreaContent(document::Reader &reader, resources::Object &view,
                        nib::Builder &builder) {
  const document::Node *guide = readSafeArea(reader, builder);
  Content content;
  content.constraints =
      makeConstraints(reader.getNode(), builder, content.named);
  Additions additions;
  addSafeArea(guide, view, content, additions, builder);
  setContent(reader.getNode(), view, content, additions, builder);
}

void setOwnConstraints(const document::Node &node, resources::Object &view,
                       nib::Builder &builder) {
  Content content;
  content.constraints = makeConstraints(node, builder, content.named);
  setContent(node, view, content, Additions(), builder);
}

bool readInset(document::Reader &reader, const char *key,
               nib::Builder &builder, Inset &inset) {
  const document::Node *node = reader.child("inset", key);
  if (!node)
    return false;
  document::Reader values(*node, builder.getPass().problems);
  inset.left = values.number("minX", 0);
  inset.top = values.number("minY", 0);
  inset.right = values.number("maxX", 0);
  inset.bottom = values.number("maxY", 0);
  return true;
}

double setSeparatorInset(document::Reader &reader, resources::Object &view,
                         nib::Builder &builder) {
  Inset inset;
  if (readInset(reader, "separatorInset", builder, inset))
    view.setData("UISeparatorInset", packDoubles({inset.top, inset.left,
                                                  inset.bottom, inset.right}));
  return inset.left;
}

resources::Object *makeViewObject(document::Reader &reader,
                                  const nib::Element &element,
                                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  // The keys of a built-in label of a cell are those of a label.
  const char *const className = isCellLabel(reader.getNode(), builder)
                                    ? "UITableViewLabel"
                                    : element.className;
  if (!reader.has("customClass") && !reader.has("customModule") &&
      !reader.has("customModuleProvider"))
    return graph.make(className, element.className);
  const nib::ClassAttributes attributes = nib::readClass(reader);
  if (attributes.name.empty()) {
    reader.refuseElement("needs the name of its custom class");
    return nullptr;
  }
  resources::Object *object =
      graph.make("UIClassSwapper", element.className);
  object->setObject(
      "UIClassName",
      graph.text("NSString",
                 target::getCustomClass(attributes.name, attributes.module,
                                        attributes.targetProvider,
                                        builder.getPass().target)
                     .name));
  object->setObject("UIOriginalClassName",
                    graph.text("NSString", className));
  return object;
}

resources::Object *makeView(document::Reader &reader,
                            const nib::Element &element,
                            nib::Builder &builder) {
  if (isEffectContent(reader.getNode()))
    return makeEffectContentView(builder);
  return makeViewObject(reader, element, builder);
}

resources::Object *makeList(nib::Builder &builder,
                            const std::vector<resources::Object *> &items) {
  resources::Object *list = builder.getGraph().list("NSMutableArray");
  for (resources::Object *item : items)
    list->append(item);
  return list;
}

void fillContainerView(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  // In a XIB it was not measured; Interface Builder does not offer it there.
  if (!builder.getPass().head.storyboard)
    reader.refuseElement("outside of a storyboard is not supported");
  fillView(reader, object, builder);
}

void fillView(document::Reader &reader, resources::Object &object,
              nib::Builder &builder) {
  if (isContentView(reader.getNode())) {
    fillAnonymousContentView(reader, object, builder);
    return;
  }
  if (!reader.requireID())
    return;
  const document::Node &node = reader.getNode();
  const document::Node *parent = node.getParent();
  const bool controllerView =
      parent && parent->getName() == "viewController";

  // The view of a controller was only measured with this mask.
  if (controllerView) {
    const document::Node *mask =
        reader.child("autoresizingMask", "autoresizingMask");
    if (mask) {
      document::Reader flags(*mask, builder.getPass().problems);
      flags.expect("widthSizable", "YES");
      flags.expect("heightSizable", "YES");
    } else {
      reader.refuseElement("without an autoresizing mask is not supported");
    }
  }
  if (!setViewValues(reader, object, builder, Usual()))
    return;

  const document::Node *guide = readSafeArea(reader, builder);
  if (controllerView && builder.getPass().head.safeAreas && !guide)
    reader.refuseElement("needs a safe area if and only if the document uses "
                         "safe areas");

  Additions additions;
  // Constraints of the content can name them.
  if (controllerView && !builder.getPass().head.safeAreas) {
    additions.supports =
        makeSupportGuides(object, additions.supportConstraints, builder);
    nameSupportGuides(*parent, additions.supports, builder);
  }

  const Content content = compileContent(reader, builder);
  addSafeArea(guide, object, content, additions, builder);
  setContent(node, object, content, additions, builder);
}

} // namespace uikit
