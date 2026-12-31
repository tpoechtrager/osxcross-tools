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

#include "uikit/buttons.h"

#include <string>
#include <vector>

#include "nib/localized-text.h"
#include "uikit/colors.h"
#include "uikit/fonts.h"
#include "uikit/image-views.h"
#include "uikit/labels.h"
#include "uikit/views.h"

namespace uikit {

namespace {

// Without the attribute, the type is the custom one, which is not written.
// Apple's ibtool drops the titles and the font of the other system types.
const document::Choice Types[] = {
    {"roundedRect", 1}, {"system", 1}, {nullptr, 0}};

const document::Choice Horizontal[] = {
    {"center", 0},  {"left", 1},     {"right", 2}, {"fill", 3},
    {"leading", 4}, {"trailing", 5}, {nullptr, 0}};

const document::Choice Vertical[] = {
    {"center", 0}, {"top", 1}, {"bottom", 2}, {"fill", 3}, {nullptr, 0}};

const document::Choice Roles[] = {
    {"normal", 0}, {"primary", 1}, {"cancel", 2}, {nullptr, 0}};

const document::Choice Behaviors[] = {
    {"pad", 1}, {"mac", 2}, {nullptr, 0}};

// The states in the order in which the archive has them.
const struct {
  const char *key;
  int64_t state;
} States[] = {{"normal", 0},
              {"highlighted", 1},
              {"disabled", 2},
              {"selected", 4},
              {"focused", 8}};

// The content of the <state> of this key; null if it has none.
resources::Object *makeContent(document::Reader &button, const char *key,
                               nib::Builder &builder) {
  const document::Node *node = button.child("state", key);
  if (!node)
    return nullptr;
  document::Reader state(*node, builder.getPass().problems);
  std::vector<std::pair<const char *, resources::Object *>> values;
  if (state.has("title") || state.child("string", "title"))
    values.emplace_back(
        "UITitle", nib::makeLocalizedText(builder, button.getNode(),
                                          std::string(key) + "Title",
                                          state.string("title", "")));
  if (state.has("image"))
    values.emplace_back("UIImage", makeImage(state, "image", builder));
  if (state.has("backgroundImage"))
    values.emplace_back("UIBackgroundImage",
                        makeImage(state, "backgroundImage", builder));
  if (const document::Node *color = state.child("color", "titleColor"))
    values.emplace_back("UITitleColor",
                        makeForegroundColor(*color, builder));
  if (const document::Node *color = state.child("color", "titleShadowColor"))
    values.emplace_back("UIShadowColor",
                        makeForegroundColor(*color, builder));
  if (values.empty())
    return nullptr;
  resources::Object *content =
      builder.getGraph().make("UIButtonContent", "UIButtonContent");
  for (const auto &value : values)
    content->setObject(value.first, value.second);
  return content;
}

void setStates(document::Reader &reader, resources::Object &button,
               nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *states = nullptr;
  for (const auto &entry : States) {
    resources::Object *content = makeContent(reader, entry.key, builder);
    if (!content)
      continue;
    if (!states) {
      states = graph.dictionary("NSMutableDictionary");
      button.setObject("UIButtonStatefulContent", states);
    }
    states->append(graph.integer(entry.state), content);
  }
}

// <inset>, written only if it is not zero.
void setInsets(document::Reader &reader, const char *key,
               const char *archiveKey, resources::Object &button,
               nib::Builder &builder) {
  const document::Node *node = reader.child("inset", key);
  if (!node)
    return;
  document::Reader inset(*node, builder.getPass().problems);
  const double top = inset.number("minY", 0), left = inset.number("minX", 0),
               bottom = inset.number("maxY", 0),
               right = inset.number("maxX", 0);
  if (top != 0 || left != 0 || bottom != 0 || right != 0)
    button.setData(archiveKey, packDoubles({top, left, bottom, right}));
}

// The flags of the button that are only written if they are set.
void setFlags(document::Reader &reader, resources::Object &button) {
  if (reader.yes("highlighted"))
    button.setBoolean("UIHighlighted", true);
  if (reader.yes("selected"))
    button.setBoolean("UISelected", true);
  if (!reader.flag("enabled", true))
    button.setBoolean("UIDisabled", true);
  if (reader.yes("pointerInteraction"))
    button.setBoolean("UIPointerInteractionEnabled", true);
  if (reader.yes("reversesTitleShadowWhenHighlighted"))
    button.setBoolean("UIReversesTitleShadowWhenHighlighted", true);
  if (reader.yes("showsTouchWhenHighlighted"))
    button.setBoolean("UIShowsTouchWhenHighlighted", true);
  if (reader.flag("adjustsImageWhenHighlighted", true))
    button.setBoolean("UIAdjustsImageWhenHighlighted", true);
  if (reader.flag("adjustsImageWhenDisabled", true))
    button.setBoolean("UIAdjustsImageWhenDisabled", true);
  if (reader.yes("adjustsImageSizeForAccessibilityContentSizeCategory"))
    button.setBoolean("UIAdjustsImageSizeForAccessibilityContentSizeCategory",
                      true);
}

} // unnamed namespace

void fillButton(document::Reader &reader, resources::Object &object,
                nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  if (!setViewValues(reader, object, builder, Usual()))
    return;

  setFlags(reader, object);
  // The title of a button with a configuration is in another place.
  if (reader.yes("hasAttributedTitle"))
    reader.refuse("hasAttributedTitle");
  const int64_t type = reader.choice("buttonType", Types, 0);
  if (type)
    object.setInteger("UIButtonType", type);
  object.setObject(
      "UIFont",
      makeFont(reader, "fontDescription", type ? 15 : 18, builder).object);
  if (const int64_t h =
          reader.choice("contentHorizontalAlignment", Horizontal, 0))
    object.setInteger("UIContentHorizontalAlignment", h);
  if (const int64_t v =
          reader.choice("contentVerticalAlignment", Vertical, 0)) {
    object.setInteger("UIContentVerticalAlignment", v);
    object.setInteger("UIContentVerticalAlignment2", v);
  }
  setLineBreakMode(reader, object, /*usual=*/5); // middleTruncation
  if (const int64_t role = reader.choice("role", Roles, 0))
    object.setInteger("UIButtonRole", role);
  if (const int64_t behavior =
          reader.choice("preferredBehavioralStyle", Behaviors, 0))
    object.setInteger("UIBehavioralStyle", behavior);
  setStates(reader, object, builder);
  setInsets(reader, "contentEdgeInsets", "UIContentEdgeInsets", object,
            builder);
  setInsets(reader, "titleEdgeInsets", "UITitleEdgeInsets", object, builder);
  setInsets(reader, "imageEdgeInsets", "UIImageEdgeInsets", object, builder);
  setShadowOffset(reader, object, "titleShadowOffset",
                  "UITitleShadowOffset", 0, builder);
  object.setObject("UIButtonConfiguration", nullptr);
  setOwnConstraints(node, object, builder);
}

} // namespace uikit
