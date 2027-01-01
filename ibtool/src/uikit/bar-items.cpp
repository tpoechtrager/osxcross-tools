/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "uikit/bar-items.h"

#include <string>
#include <vector>

#include "document/reader.h"
#include "nib/localized-text.h"
#include "uikit/colors.h"
#include "uikit/connection-entries.h"
#include "uikit/image-views.h"
#include "uikit/symbol-images.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

const document::Choice LargeTitles[] = {
    {"automatic", 0}, {"always", 1}, {"never", 2}, {nullptr, 0}};

const document::Choice ItemStyles[] = {
    {"plain", 0}, {"bordered", 1}, {"done", 2}, {nullptr, 0}};

const document::Choice SystemItems[] = {
    {"done", 0},          {"cancel", 1},        {"edit", 2},
    {"save", 3},          {"add", 4},           {"flexibleSpace", 5},
    {"fixedSpace", 6},    {"compose", 7},       {"reply", 8},
    {"action", 9},        {"organize", 10},     {"bookmarks", 11},
    {"search", 12},       {"refresh", 13},      {"stop", 14},
    {"camera", 15},       {"trash", 16},        {"play", 17},
    {"pause", 18},        {"rewind", 19},       {"fastForward", 20},
    {"undo", 21},         {"redo", 22},         {"pageCurl", 23},
    {nullptr, 0}};

const document::Choice TabSystemItems[] = {
    {"more", 0},     {"favorites", 1},  {"featured", 2},
    {"topRated", 3}, {"recents", 4},    {"contacts", 5},
    {"history", 6},  {"bookmarks", 7},  {"search", 8},
    {"downloads", 9}, {"mostRecent", 10}, {"mostViewed", 11},
    {nullptr, 0}};

// A text of an item that is written if it is not empty.
resources::Object *readText(document::Reader &reader, const char *attribute,
                            nib::Builder &builder) {
  const std::string text = reader.text(attribute, "");
  if (text.empty())
    return nullptr;
  return nib::makeLocalizedText(builder, reader.getNode(), attribute, text);
}

void setText(document::Reader &reader, resources::Object &object,
             const char *attribute, const char *key, nib::Builder &builder) {
  if (resources::Object *text = readText(reader, attribute, builder))
    object.setObject(key, text);
}

// 'object' gets the item or view of the child as 'key', and UINibObjectsKey
// lists it after the object.
resources::Object *addChild(document::Reader &reader,
                            resources::Object &object, const char *element,
                            const char *childKey, const char *key,
                            nib::Builder &builder) {
  const document::Node *node = reader.child(element, childKey);
  if (!node)
    return nullptr;
  resources::Object *child = builder.compile(*node);
  if (!child)
    return nullptr;
  object.setObject(key, child);
  getNote(reader.getNode(), builder).references.push_back(child);
  return child;
}

// The buttons of one side of a navigation bar: one with a key or a list. Both
// give the list and its first button.
void setSide(document::Reader &reader, resources::Object &object,
             const char *childKey, const char *listName, const char *key,
             const char *listKey, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node *single = reader.child("barButtonItem", childKey);
  const document::Node *list = reader.child(listName, "");
  std::vector<const document::Node *> nodes;
  if (single)
    nodes.push_back(single);
  if (list) {
    document::Reader all(*list, builder.getPass().problems);
    if (single || list->getChildren().empty())
      all.refuseElement("of this kind is not supported");
    nodes.assign(list->getChildren().begin(), list->getChildren().end());
  }
  if (nodes.empty())
    return;
  resources::Object *items = graph.list("NSArray");
  for (const document::Node *node : nodes) {
    resources::Object *item = builder.compile(*node);
    if (!item)
      return;
    if (items->getItems().empty())
      object.setObject(key, item);
    items->append(item);
    getNote(reader.getNode(), builder).references.push_back(item);
  }
  object.setObject(listKey, items);
}

// The image of 'attribute', which "catalog" makes a symbol.
void setImage(document::Reader &reader, resources::Object &object,
              const char *attribute, const char *key, nib::Builder &builder) {
  if (reader.has(attribute))
    if (resources::Object *image = makeImage(reader, attribute, builder))
      object.setObject(key, image);
}

// "image" with "catalog" for a symbol. A configuration of a symbol and an
// <imageReference> stay unread.
void setOwnImage(document::Reader &reader, resources::Object &object,
                 nib::Builder &builder) {
  if (!reader.has("catalog")) {
    setImage(reader, object, "image", "UIImage", builder);
    return;
  }
  const document::Node &node = reader.getNode();
  if (document::findChild(node, "imageReference", "image") ||
      document::findChild(node, "preferredSymbolConfiguration",
                          "preferredSymbolConfiguration"))
    return;
  const StateImage image = makeStateImage(reader, builder);
  if (image.image)
    object.setObject("UIImage", image.image);
}

void setColor(document::Reader &reader, resources::Object &object,
              const char *childKey, const char *key, nib::Builder &builder) {
  if (const document::Node *color = reader.child("color", childKey))
    object.setObject(key, makeForegroundColor(*color, builder));
}

void setTag(document::Reader &reader, resources::Object &object) {
  if (const int64_t tag = reader.integer("tag", 0))
    object.setInteger("UITag", tag);
}

} // unnamed namespace

std::vector<const document::Node *>
getViewItems(const document::Node &controller) {
  std::vector<const document::Node *> items;
  for (const document::Node *child : controller.getChildren())
    if (child->getName() == "navigationItem" ||
        child->getName() == "toolbarItems")
      items.push_back(child);
  return items;
}

resources::Object *makeAttributedTitle(resources::Object &title,
                                       nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *&none = builder.getNamed("titleAttributes");
  if (!none)
    none = graph.dictionary("NSDictionary");
  resources::Object *attributed =
      graph.make("NSAttributedString", "NSAttributedString");
  attributed->setObject("NSString", &title);
  attributed->setObject("NSAttributes", none);
  return attributed;
}

void fillNavigationItem(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  if (!reader.requireID())
    return;
  if (const document::Node *nil = reader.child("nil", "title"))
    document::Reader(*nil, builder.getPass().problems);
  if (resources::Object *title = readText(reader, "title", builder)) {
    object.setObject("UITitle", title);
    object.setObject("UIAttributedTitle",
                     makeAttributedTitle(*title, builder));
  }
  if (reader.has("prompt")) {
    resources::Object *prompt = readText(reader, "prompt", builder);
    if (prompt)
      object.setObject("UIPrompt", prompt);
    else
      reader.refuse("prompt");
  }
  object.setInteger("UILargeTitleDisplayMode",
                    reader.choice("largeTitleDisplayMode", LargeTitles, 0));
  if (reader.flag("leftItemsSupplementBackButton", false))
    object.setBoolean("UILeftItemsSupplementBackButton", true);
  addChild(reader, object, "barButtonItem", "backBarButtonItem",
           "UIBackBarButtonItem", builder);
  if (!addChild(reader, object, "view", "titleView", "UITitleView", builder))
    addChild(reader, object, "imageView", "titleView", "UITitleView", builder);
  setSide(reader, object, "leftBarButtonItem", "leftBarButtonItems",
          "UILeftBarButtonItem", "UILeftBarButtonItems", builder);
  setSide(reader, object, "rightBarButtonItem", "rightBarButtonItems",
          "UIRightBarButtonItem", "UIRightBarButtonItems", builder);
  // The empty lists of the top object are this one, too.
  resources::Object *&none = builder.getNamed(EmptyListName);
  if (!none)
    none = graph.list("NSArray");
  object.setObject("UICenterItemGroups", none);
}

void fillBarButtonItem(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  if (!reader.requireID())
    return;
  if (reader.flag("enabled", true))
    object.setBoolean("UIEnabled", true);
  if (reader.has("systemItem")) {
    const int64_t item = reader.choice("systemItem", SystemItems, 0);
    object.setBoolean("UIIsSystemItem", true);
    object.setInteger("UISystemItem", item);
    // The two spaces.
    if (item == 5 || item == 6)
      object.setBoolean("UIHidesSharedBG", true);
  }
  if (const int64_t style = reader.choice("style", ItemStyles, 1))
    object.setInteger("UIStyle", style);
  setTag(reader, object);
  setText(reader, object, "title", "UITitle", builder);
  const double width = reader.number("width", 0);
  if (width != 0)
    object.setNumber("UIWidth", width);
  setColor(reader, object, "tintColor", "UITintColor", builder);
  setOwnImage(reader, object, builder);
  setImage(reader, object, "landscapeImage", "UILandscapeImagePhone", builder);
  if (!addChild(reader, object, "view", "customView", "UICustomView",
                builder))
    addChild(reader, object, "button", "customView", "UICustomView", builder);
}

void fillTabBarItem(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  if (!reader.requireID())
    return;
  if (reader.has("systemItem"))
    object.setInteger("UISystemItem",
                      reader.choice("systemItem", TabSystemItems, 0));
  if (reader.flag("enabled", true))
    object.setBoolean("UIEnabled", true);
  // Unlike the other texts, an empty title is written.
  if (reader.has("title")) {
    resources::Object *title = readText(reader, "title", builder);
    object.setObject("UITitle", title ? title : graph.text("NSString", ""));
  }
  setOwnImage(reader, object, builder);
  // A symbol beside a selected image was not measured.
  if (!reader.has("catalog"))
    setImage(reader, object, "selectedImage", "UISelectedTemplateImage",
             builder);
  if (reader.has("badgeValue")) {
    resources::Object *badge = readText(reader, "badgeValue", builder);
    if (badge)
      object.setObject("UIBadgeValue", badge);
    else
      reader.refuse("badgeValue");
  }
  setColor(reader, object, "badgeColor", "UIBadgeColor", builder);
  setTag(reader, object);
}

void readItems(document::Reader &controller, resources::Object &object,
               nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const char *const items[][3] = {
      {"navigationItem", "navigationItem", "UINavigationItem"},
      {"tabBarItem", "tabBarItem", "UITabBarItem"}};
  for (const auto &item : items)
    if (const document::Node *node = controller.child(item[0], item[1]))
      if (resources::Object *compiled = builder.compile(*node))
        object.setObject(item[2], compiled);
  const document::Node *list = controller.child("toolbarItems", "");
  if (!list)
    return;
  document::Reader all(*list, builder.getPass().problems);
  if (list->getChildren().empty())
    return;
  if (controller.getNode().getName() == "tabBarController")
    all.refuseElement("of a tab bar controller is not supported");
  resources::Object *toolbar = graph.list("NSArray");
  for (const document::Node *node : list->getChildren())
    if (resources::Object *compiled = builder.compile(*node))
      toolbar->append(compiled);
  object.setObject("UIToolbarItems", toolbar);
}

void placeItems(const document::Node &controller, size_t member,
                std::map<const document::Node *, int64_t> &places) {
  std::vector<const document::Node *> items;
  const auto add = [&](const document::Node &parent, const char *element,
                       const char *key) {
    if (const document::Node *node =
            document::findChild(parent, element, key))
      items.push_back(node);
  };
  const auto addList = [&](const document::Node &parent, const char *name) {
    if (const document::Node *list = document::findChild(parent, name, ""))
      items.insert(items.end(), list->getChildren().begin(),
                   list->getChildren().end());
  };
  if (const document::Node *item = document::findChild(
          controller, "navigationItem", "navigationItem")) {
    add(*item, "barButtonItem", "backBarButtonItem");
    add(*item, "barButtonItem", "leftBarButtonItem");
    addList(*item, "leftBarButtonItems");
    add(*item, "barButtonItem", "rightBarButtonItem");
    addList(*item, "rightBarButtonItems");
  }
  addList(controller, "toolbarItems");
  for (size_t i = 0; i < items.size(); ++i)
    places[items[i]] =
        int64_t(member) * TemplatePlaces - static_cast<int64_t>(i);
}

void listItems(const document::Node &controller, nib::Builder &builder) {
  const char *const items[] = {"navigationItem", "tabBarItem", "toolbar"};
  for (const char *name : items)
    if (const document::Node *node =
            document::findChild(controller, name, name))
      if (resources::Object *item = builder.findObject(*node))
        getNote(controller, builder).references.push_back(item);
}

void listToolbarItems(const document::Node &controller,
                      nib::Builder &builder) {
  if (const document::Node *list =
          document::findChild(controller, "toolbarItems", ""))
    for (const document::Node *node : list->getChildren())
      if (resources::Object *item = builder.findObject(*node))
        getNote(controller, builder).references.push_back(item);
}

int getTemplateRank(const document::Node &node,
                    const document::Node &controller) {
  if (node.getParent() == &controller)
    return 0;
  const document::Node *part = &node, *below = &node;
  while (part->getParent() && part->getParent() != &controller) {
    below = part;
    part = part->getParent();
  }
  if (part->getName() == "toolbarItems")
    return 2;
  if (part->getName() != "navigationItem")
    return 1;
  const std::string &key = below->getName() == "leftBarButtonItems" ||
                                   below->getName() == "rightBarButtonItems"
                               ? below->getName()
                               : below->getKey();
  if (key == "backBarButtonItem")
    return 3;
  return key.compare(0, 4, "left") == 0 ? 4 : 5;
}

} // namespace uikit
