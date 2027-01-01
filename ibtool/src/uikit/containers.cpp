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

#include "uikit/containers.h"

#include <map>

#include "shared/values.h"
#include "uikit/colors.h"
#include "uikit/controllers.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

// Of a bar, whatever the frame of the document says.
const double BarHeight = 54;

bool isTabBarController(const document::Node &node) {
  return node.getName() == "tabBarController";
}

// An empty list that the object gets as 'key'.
resources::Object *addList(resources::Graph &graph, resources::Object &object,
                           const char *key, const char *className) {
  resources::Object *list = graph.list(className);
  object.setObject(key, list);
  return list;
}

// What a controller lists of its children, and its bar of their items.
struct Lists {
  std::vector<resources::Object *> children;
  resources::Object *items;
};

Lists makeLists(const document::Node &parent, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object &controller = *builder.findObject(parent);
  const bool tabs = isTabBarController(parent);
  Lists lists;
  lists.children.push_back(addList(graph, controller,
                                   "UIChildViewControllers",
                                   "NSMutableArray"));
  if (tabs)
    lists.children.push_back(addList(graph, controller,
                                     "UICustomizableViewControllers",
                                     "NSMutableArray"));
  lists.children.push_back(
      addList(graph, controller, "UIViewControllers", "NSMutableArray"));
  lists.items = addList(graph, *builder.getNamed(getBarName(parent)), "UIItems",
                        tabs ? "NSArray" : "NSMutableArray");
  return lists;
}

// The item that the bar of 'parent' has for 'child', which has none of its
// own. A reference to another storyboard does not get it.
resources::Object *makeItem(const document::Node &parent,
                            const document::Node &child,
                            nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *title = builder.getNamed(getTitleName(child));
  const bool tabs = isTabBarController(parent);
  resources::Object *item =
      tabs ? graph.make("UITabBarItem", "UITabBarItem")
           : graph.make("UINavigationItem", "UINavigationItem");
  if (title)
    item->setObject("UITitle", title);
  if (tabs) {
    item->setBoolean("UIEnabled", true);
    item->setBoolean("UISpringLoaded", true);
  } else {
    if (title) {
      resources::Object *attributed =
          graph.make("NSAttributedString", "NSAttributedString");
      attributed->setObject("NSString", title);
      attributed->setObject("NSAttributes", graph.dictionary("NSDictionary"));
      item->setObject("UIAttributedTitle", attributed);
    }
    item->setInteger("UILargeTitleDisplayMode", 0);
    item->setObject("UINavigationBar", builder.getNamed(getBarName(parent)));
  }
  if (child.getName() != "viewControllerPlaceholder")
    builder.findObject(child)->setObject(
        tabs ? "UITabBarItem" : "UINavigationItem", item);
  return item;
}

} // unnamed namespace

bool isContainer(const document::Node &controller) {
  return isTabBarController(controller) ||
         controller.getName() == "navigationController";
}

std::string getBarName(const document::Node &controller) {
  return "bar " + controller.getID();
}

std::string getTitleName(const document::Node &controller) {
  return "title " + controller.getID();
}

void checkRelationships(const Storyboard &storyboard,
                        document::Problems &problems) {
  for (const Controller &controller : storyboard.controllers) {
    const document::Node &node = *controller.node;
    const bool tabs = isTabBarController(node);
    for (const document::Node *segue : controller.relationships) {
      const std::string *relationship =
          document::findValue(*segue, "relationship");
      if (!isContainer(node) || !relationship ||
          *relationship !=
              (tabs ? "viewControllers" : "rootViewController"))
        problems.add(*segue, document::describe(*segue) + " of a <" +
                                 node.getName() + "> is not supported.");
    }
    // Without a child there may be nothing else that reads an empty list.
    if (const document::Node *list = document::findChild(node, "connections",
                                                         ""))
      if (isContainer(node) && list->getChildren().empty())
        document::Reader(*list, problems);
    if (!tabs && controller.relationships.size() > 1)
      problems.add(node, "A navigation controller with two root view "
                         "controllers is not supported.");
  }
}

void fillBar(document::Reader &reader, resources::Object &object,
             nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  if (!reader.requireID())
    return;
  const bool tabs = reader.getNode().getName() == "tabBar";
  if (reader.has("contentMode"))
    reader.expect("contentMode", "scaleToFill");
  double x = 0, y = 0;
  if (const document::Node *node = reader.child("rect", "frame")) {
    document::Reader rect(*node, builder.getPass().problems);
    x = rect.number("x", 0);
    y = rect.number("y", 0);
    rect.number("width", 0);
    rect.number("height", 0);
  }
  // Whatever they say, a bar is as wide as its controller and resizes with it.
  if (const document::Node *mask =
          reader.child("autoresizingMask", "autoresizingMask")) {
    document::Reader flags(*mask, builder.getPass().problems);
    shared::readAutoresizingBits(flags);
  }

  object.setData("UIBounds", packDoubles({0, 0, 0, BarHeight}));
  object.setData("UICenter", packDoubles({x, y + BarHeight / 2}));
  if (tabs)
    if (const document::Node *color = reader.child("color", "backgroundColor"))
      object.setObject("UIBackgroundColor",
                       makeForegroundColor(*color, builder));
  // The bar of a navigation controller has the tintColor of the document.
  if (!tabs)
    if (const document::Node *color = getDocumentTint(builder.getPass())) {
      resources::Object *made = makeForegroundColor(*color, builder);
      if (!isInheritedTint(*color))
        object.setObject("UITintColor", made);
    }
  object.setBoolean("UIDeepDrawRect", true);
  if (tabs)
    object.setBoolean("UIOpaque", true);
  object.setBoolean("UIAutoresizeSubviews", true);
  object.setInteger("UIAutoresizingMask", tabs ? 10 : 2);
  object.setObject("UIViewContentHuggingPriority",
                   graph.text("NSString", "{250, 250}"));
  if (!tabs) {
    object.setData("UIViewLayoutMargins", packDoubles({0, 0, 0, 0}));
    object.setBoolean("UIViewLayoutMarginsAreDirectional", true);
    object.setBoolean("UIIsLocked", true);
    object.setInteger("UIBarPosition", 2);
  }
  setClosing(object);
  object.setInteger("UIBarTranslucence", 1);
}

void fillContainer(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  fillController(reader, object, builder);
  const bool tabs = isTabBarController(reader.getNode());
  const char *element = tabs ? "tabBar" : "navigationBar";
  // What the editor keeps of the controllers and the toolbar items.
  if (const document::Node *nil = reader.child("nil", ""))
    document::Reader(*nil, builder.getPass().problems)
        .expect("name", "viewControllers");
  if (const document::Node *items = reader.child("toolbarItems", ""))
    document::Reader(*items, builder.getPass().problems);
  const document::Node *node = reader.child(element, element);
  if (!node) {
    reader.refuseElement("without a bar is not supported");
    return;
  }
  resources::Object *bar = builder.compile(*node);
  if (!bar)
    return;
  bar->setObject("UIDelegate", &object);
  object.setObject(tabs ? "UITabBar" : "UINavigationBar", bar);
  builder.getNamed(getBarName(reader.getNode())) = bar;
  getNote(reader.getNode(), builder).references.push_back(bar);
}

void addChildren(const Archive &archive, nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  std::map<size_t, Lists> lists; // by the parent
  // A container may be without its bar then, which is refused.
  if (!problems.empty())
    return;
  for (size_t i = 1; i < archive.members.size(); ++i) {
    const Member &member = archive.members[i];
    const document::Node &parent = *archive.members[member.parent].node;
    // The segue and its list are read with the child that they make.
    document::Reader segue(*member.relationship, problems);
    segue.requireID();
    segue.text("kind", "");
    segue.text("relationship", "");
    segue.reference("destination");
    if (const document::Node *list = document::findChild(parent,
                                                         "connections", ""))
      document::Reader(*list, problems);

    auto at = lists.find(member.parent);
    if (at == lists.end())
      at = lists.emplace(member.parent, makeLists(parent, builder)).first;
    resources::Object *child = builder.findObject(*member.node);
    for (resources::Object *list : at->second.children)
      list->append(child);
    child->setObject("UIParentViewController", builder.findObject(parent));
    getNote(parent, builder).references.push_back(child);
    at->second.items->append(makeItem(parent, *member.node, builder));
  }
  // Without a child, a tab bar controller still has two of its lists, and its
  // bar has its list of items.
  for (size_t i = 0; i < archive.members.size(); ++i) {
    const document::Node &node = *archive.members[i].node;
    if (!isTabBarController(node) || lists.count(i))
      continue;
    resources::Object &controller = *builder.findObject(node);
    addList(builder.getGraph(), controller, "UICustomizableViewControllers",
            "NSMutableArray");
    addList(builder.getGraph(), controller, "UIViewControllers",
            "NSMutableArray");
    addList(builder.getGraph(), *builder.getNamed(getBarName(node)), "UIItems",
            "NSArray");
  }
}

} // namespace uikit
