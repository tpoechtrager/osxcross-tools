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

#include <algorithm>
#include <map>
#include <set>

#include "uikit/bar-items.h"
#include "uikit/controllers.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

bool isTabBarController(const document::Node &node) {
  return node.getName() == "tabBarController";
}

// A split view controller has no bar.
bool isSplitController(const document::Node &node) {
  return node.getName() == "splitViewController";
}

std::string getRelationship(const document::Node &segue) {
  const std::string *relationship =
      document::findValue(segue, "relationship");
  return relationship ? *relationship : std::string();
}

bool isRelationshipOf(const document::Node &parent,
                      const std::string &relationship) {
  if (isSplitController(parent))
    return relationship == "masterViewController" ||
           relationship == "detailViewController";
  return relationship == (isTabBarController(parent) ? "viewControllers"
                                                     : "rootViewController");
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
  lists.items = nullptr;
  if (isSplitController(parent))
    return lists;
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

// A split view controller lists its master before its detail, whatever the
// order of the segues.
void addSplitChildren(const Archive &archive, std::map<size_t, Lists> &lists,
                      nib::Builder &builder) {
  for (const char *relationship :
       {"masterViewController", "detailViewController"})
    for (size_t i = 1; i < archive.members.size(); ++i) {
      const Member &member = archive.members[i];
      if (isSplitController(*archive.members[member.parent].node) &&
          getRelationship(*member.relationship) == relationship)
        lists.at(member.parent).children[0]->append(
            builder.findObject(*member.node));
    }
  // The objects of the detail are listed before those of the master.
  for (const char *relationship :
       {"detailViewController", "masterViewController"})
    for (size_t i = 1; i < archive.members.size(); ++i) {
      const Member &member = archive.members[i];
      const document::Node &parent = *archive.members[member.parent].node;
      if (isSplitController(parent) &&
          getRelationship(*member.relationship) == relationship)
        getNote(parent, builder)
            .references.push_back(builder.findObject(*member.node));
    }
  // Unlike the other containers, it lists its segue templates after them.
  for (const Member &member : archive.members)
    if (isSplitController(*member.node)) {
      std::vector<resources::Object *> &references =
          getNote(*member.node, builder).references;
      std::stable_partition(
          references.begin(), references.end(),
          [](const resources::Object *object) {
            const std::string &name = object->getClassName();
            return name.find("SegueTemplate") == std::string::npos;
          });
    }
}

// The item that the bar of 'parent' has for 'child': that of the child, or a
// new one, which a reference to another storyboard does not get.
resources::Object *makeItem(const document::Node &parent,
                            const document::Node &child,
                            nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const bool tabs = isTabBarController(parent);
  resources::Object *bar = builder.getNamed(getBarName(parent));
  const char *name = tabs ? "tabBarItem" : "navigationItem";
  if (const document::Node *node = document::findChild(child, name, name)) {
    resources::Object *own = builder.findObject(*node);
    if (own && !tabs)
      own->setObject("UINavigationBar", bar);
    return own;
  }
  resources::Object *title = builder.getNamed(getTitleName(child));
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
      item->setObject("UIAttributedTitle",
                      makeAttributedTitle(*title, builder));
    }
    item->setInteger("UILargeTitleDisplayMode", 0);
    item->setObject("UINavigationBar", bar);
  }
  if (child.getName() != "viewControllerPlaceholder")
    builder.findObject(child)->setObject(
        tabs ? "UITabBarItem" : "UINavigationItem", item);
  return item;
}

void setToolbar(document::Reader &reader, resources::Object &object,
                nib::Builder &builder) {
  const document::Node *node = reader.child("toolbar", "toolbar");
  if (reader.has("toolbarHidden") && !reader.flag("toolbarHidden", true))
    object.setBoolean("UIToolbarShown", true);
  if (!node)
    return;
  // listItems() lists it, after the item of the controller in a tab bar.
  if (resources::Object *toolbar = builder.compile(*node))
    object.setObject("UIToolbar", toolbar);
}

} // unnamed namespace

bool isContainer(const document::Node &controller) {
  return isTabBarController(controller) || isSplitController(controller) ||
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
    for (size_t child : controller.children)
      if (isSplitController(*storyboard.controllers[child].node) && !tabs)
        problems.add(node, "A split view controller that is not the child of "
                           "a tab bar controller is not supported.");
    for (const document::Node *segue : controller.relationships)
      if (!isContainer(node) ||
          !isRelationshipOf(node, getRelationship(*segue)))
        problems.add(*segue, document::describe(*segue) + " of a <" +
                                 node.getName() + "> is not supported.");
    // Without a child there may be nothing else that reads an empty list.
    if (const document::Node *list = document::findChild(node, "connections",
                                                         ""))
      if (isContainer(node) && list->getChildren().empty())
        document::Reader(*list, problems);
    if (isSplitController(node)) {
      std::set<std::string> found;
      for (const document::Node *segue : controller.relationships)
        found.insert(getRelationship(*segue));
      if (controller.relationships.size() != 2 || found.size() != 2)
        problems.add(node, "A split view controller without one master and "
                           "one detail controller is not supported.");
    } else if (!tabs && controller.relationships.size() > 1) {
      problems.add(node, "A navigation controller with two root view "
                         "controllers is not supported.");
    }
  }
}

void fillContainer(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  fillController(reader, object, builder);
  const bool tabs = isTabBarController(reader.getNode());
  if (isSplitController(reader.getNode())) {
    object.setInteger("UISplitViewControllerPrimaryEdge", 0);
    return;
  }
  const char *element = tabs ? "tabBar" : "navigationBar";
  // What the editor keeps of the controllers.
  if (const document::Node *nil = reader.child("nil", ""))
    document::Reader(*nil, builder.getPass().problems)
        .expect("name", "viewControllers");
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
  if (!tabs)
    setToolbar(reader, object, builder);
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
    child->setObject("UIParentViewController", builder.findObject(parent));
    // addSplitChildren() does the rest for those of a split view controller.
    if (isSplitController(parent))
      continue;
    for (resources::Object *list : at->second.children)
      list->append(child);
    getNote(parent, builder).references.push_back(child);
    if (resources::Object *item = makeItem(parent, *member.node, builder))
      at->second.items->append(item);
  }
  addSplitChildren(archive, lists, builder);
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
