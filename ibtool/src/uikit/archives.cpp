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

#include "uikit/archives.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "uikit/accessibility.h"
#include "uikit/bar-items.h"
#include "uikit/cell-archives.h"
#include "uikit/cells.h"
#include "uikit/connections.h"
#include "uikit/containers.h"
#include "uikit/constraints.h"
#include "uikit/controllers.h"
#include "uikit/proxies.h"
#include "uikit/runtime-attributes.h"
#include "uikit/segues.h"
#include "uikit/size-classes.h"
#include "uikit/static-cells.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

// A list that the NIB may not have: null or empty for none.
resources::Object *orNone(resources::Object *list, resources::Object *none) {
  return list && !list->getItems().empty() ? list : none;
}

// What a NIB has beside its objects. Any of them may be null.
struct Lists {
  resources::Object *connections;
  resources::Object *accessibility;
  resources::Object *traitStorages;
};

// Ends every NIB: lists what the objects at the top refer to, and writes the
// object at the top, whose empty lists are one object. 'attributes' says
// whether runtime attributes of the document go into the NIB.
bool finishArchive(nib::Builder &builder,
                   const std::vector<resources::Object *> &top,
                   const Lists &lists, bool attributes, util::Bytes &data) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *topLevel = graph.list("NSArray");
  for (resources::Object *object : top)
    topLevel->append(object);
  const std::vector<resources::Object *> all = listObjects(top, builder);
  resources::Object *listed = graph.list("NSArray");
  for (resources::Object *object : all)
    listed->append(object);
  resources::Object *pairs =
      attributes ? makeKeyValuePairs(all, builder) : nullptr;

  resources::Object *root = graph.make("NSObject", "NSObject");
  resources::Object *none = builder.getNamed(EmptyListName);
  if (!none)
    none = graph.list("NSArray");
  root->setObject("UINibTopLevelObjectsKey", topLevel);
  root->setObject("UINibObjectsKey", listed);
  root->setObject("UINibConnectionsKey", orNone(lists.connections, none));
  root->setObject("UINibVisibleWindowsKey", none);
  root->setObject("UINibAccessibilityConfigurationsKey",
                  orNone(lists.accessibility, none));
  root->setObject("UINibTraitStorageListsKey",
                  orNone(lists.traitStorages, none));
  root->setObject("UINibKeyValuePairsKey", orNone(pairs, none));
  root->setInteger("IBUINibLNEVersionKey", 1);
  return builder.finish(*root, data);
}

// A safe area that no constraint uses is not in the NIB.
void leaveOutGuides(const document::Node &node, nib::Builder &builder) {
  if (node.getName() == "viewLayoutGuide" && builder.contains(node) &&
      !builder.findObject(node))
    builder.leaveOut(node);
  for (const document::Node *child : node.getChildren())
    leaveOutGuides(*child, builder);
}

// The proxy that stands at the top of a NIB of a storyboard for what the code
// that loads it hands over.
resources::Object *makeStoryboardProxy(resources::Graph &graph,
                                       TopObject::Kind kind) {
  return makeProxy(graph, kind == TopObject::FILES_OWNER ? "IBFilesOwner"
                          : kind == TopObject::FIRST_RESPONDER
                              ? "IBFirstResponder"
                              : "UIStoryboardPlaceholder");
}

// What the views of a controller cannot have in the way of connections.
void checkConnection(const Connection &connection,
                     document::Problems &problems) {
  // Apple's ibtool crashes on an outlet of an object to itself.
  if (connection.source == connection.destination &&
      connection.kind != Connection::EMBED)
    problems.add(*connection.node,
                 document::describe(*connection.node) +
                     " connects an object to itself, which is not supported.");
}

// Of the connections between the objects of a controller NIB, what Apple's
// ibtool writes as the document has it.
void checkControllerConnection(
    const Connection &connection,
    const std::set<const document::Node *> &controllers,
    const document::Node *firstResponder, document::Problems &problems) {
  checkConnection(connection, problems);
  const bool ofController = controllers.count(connection.source);
  const bool toResponder =
      firstResponder && connection.destination == firstResponder;
  // It drops an outlet to the First Responder of a controller and of a
  // recognizer. Collections of recognizers were not measured.
  const bool supported =
      connection.kind == Connection::ACTION
          ? !ofController
          : !toResponder &&
                (connection.kind != Connection::COLLECTION || ofController);
  if (!supported)
    problems.add(*connection.node,
                 document::describe(*connection.node) +
                     " outside of the view of a controller is not supported.");
}

// The NIB of these views and objects: all of a XIB, or with 'viewArchive' the
// view of a controller or a prototype, which has proxies for 'outside' in this
// order.
bool makeObjectNib(const nib::Pass &pass, const nib::Part &part,
                   const Archive *viewArchive,
                   const std::vector<const document::Node *> &outside,
                   util::Bytes &data) {
  const bool prototype = viewArchive && viewArchive->kind == Archive::CELL;
  const document::Node *controllerView =
      viewArchive && !prototype ? viewArchive->principal : nullptr;
  nib::Builder builder(pass, part, prototype);
  resources::Graph &graph = builder.getGraph();
  Lists lists = {nullptr, nullptr, graph.list("NSArray")};
  builder.getNamed(TraitStoragesName) = lists.traitStorages;

  // A XIB lists its proxies itself.
  std::vector<TopObject> objects;
  if (viewArchive)
    objects = viewArchive->topLevel;
  else
    for (const document::Node *root : part.roots)
      objects.push_back({TopObject::OBJECT, root});
  for (const document::Node *root : part.roots) {
    readSizeClasses(*root, viewArchive != nullptr, builder);
    findConstrained(*root, builder);
  }
  std::vector<resources::Object *> top;
  Surroundings surroundings;
  surroundings.view = controllerView;
  surroundings.prototype = prototype ? viewArchive->principal : nullptr;
  // The proxies for the outside objects follow that of the First Responder, in
  // the order of their numbers.
  std::vector<resources::Object *> proxies;
  for (const document::Node *node : outside) {
    resources::Object *proxy = graph.make("UIProxyObject", "UIProxyObject");
    proxy->setObject(
        "UIProxiedObjectIdentifier",
        graph.text("NSString", getUpstreamName(proxies.size() + 1)));
    proxies.push_back(proxy);
    surroundings.proxies[node] = {proxy, true, proxies.size()};
  }
  if (viewArchive)
    announceCellNibs(*viewArchive, builder);
  for (const TopObject &object : objects) {
    if (object.kind != TopObject::OBJECT) {
      top.push_back(makeStoryboardProxy(graph, object.kind));
      if (object.kind == TopObject::FILES_OWNER) {
        surroundings.owner = top.back();
        continue;
      }
      if (object.node)
        surroundings.proxies[object.node] = {top.back(), false, 0};
      top.insert(top.end(), proxies.begin(), proxies.end());
      continue;
    }
    resources::Object *compiled = builder.compile(*object.node);
    if (compiled)
      top.push_back(compiled);
    else if (viewArchive)
      return false;
  }
  for (const document::Node *root : part.roots)
    leaveOutGuides(*root, builder);
  surroundings.dataSource = builder.getNamed(StaticDataSourceName);
  if (surroundings.dataSource)
    top.push_back(surroundings.dataSource);

  if (viewArchive)
    for (const Connection &connection : viewArchive->connections)
      checkConnection(connection, pass.problems);
  lists.connections = makeConnections(viewArchive ? viewArchive->connections
                                                  : readXibConnections(builder),
                                      surroundings, builder);
  // Only an end of a connection has a number.
  if (viewArchive && outside.size() != viewArchive->outside.size())
    pass.problems.add(*viewArchive->principal,
                      "A connection of this view is not supported.");
  lists.accessibility = makeAccessibility(builder);
  // Their order is that of the views in a XIB, but not always in a storyboard.
  if (viewArchive && lists.accessibility->getItems().size() > 1)
    pass.problems.add(*viewArchive->principal,
                      prototype ? "More than one view with accessibility in a "
                                  "prototype is not supported."
                                : "More than one view with accessibility in "
                                  "the view of a controller is not "
                                  "supported.");
  addSizeClasses(part.roots, builder, *lists.traitStorages);
  if (viewArchive && !addCellNibs(*viewArchive, surroundings, builder))
    return false;
  return finishArchive(builder, top, lists, /*attributes=*/true, data);
}

} // unnamed namespace

std::string getUpstreamName(size_t number) {
  return "UpstreamPlaceholder-" + std::to_string(number);
}

bool makeXibNib(const nib::Pass &pass,
                const std::vector<const document::Node *> &roots,
                util::Bytes &data) {
  nib::Part part;
  part.roots = roots;
  return makeObjectNib(pass, part, nullptr, {}, data);
}

bool makeViewNib(const nib::Pass &pass, const Archive &archive,
                 const std::vector<const document::Node *> &outside,
                 util::Bytes &data) {
  return makeObjectNib(pass, archive.part, &archive, outside, data);
}

bool makeCellNib(const nib::Pass &pass, const Archive &archive,
                 std::vector<const document::Node *> &outside,
                 util::Bytes &data) {
  outside = numberOutside(archive, pass);
  return makeObjectNib(pass, archive.part, &archive, outside, data);
}

bool makeControllerNib(
    const nib::Pass &pass, const Archive &archive,
    const std::vector<std::vector<const document::Node *>> &outside,
    util::Bytes &data) {
  nib::Builder builder(pass, archive.part);
  resources::Graph &graph = builder.getGraph();

  // What the controllers have to know before they are compiled: the objects
  // beside them, which they keep in the order of the document, whether a
  // selector creates them and the lists of their templates. Only whether there
  // is an object counts for the second. Without outside objects, all have one
  // empty table of them.
  std::set<const document::Node *> controllers;
  std::vector<std::vector<const document::Node *>> others(
      archive.members.size());
  resources::Object *noOutside = graph.dictionary("NSDictionary");
  std::set<const document::Node *> atTop;
  for (const TopObject &object : archive.topLevel)
    if (object.kind == TopObject::OBJECT)
      atTop.insert(object.node);
  for (size_t i = 0; i < archive.members.size(); ++i) {
    const Member &member = archive.members[i];
    const document::Node &node = *member.node;
    if (!controllers.insert(&node).second) {
      pass.problems.add(node, "A view controller that is twice in one NIB is "
                              "not supported.");
      return false;
    }
    // Its scene has them.
    for (const document::Node *object : node.getParent()->getChildren())
      if (object != &node && atTop.count(object))
        others[i].push_back(object);
    if (!others[i].empty())
      builder.getNamed(getKeptObjectsName(node)) = graph.list("NSArray");
    if (member.created)
      builder.getNamed(getCreatedName(node)) = graph.list("NSArray");
    if (!member.segues.empty())
      builder.getNamed(getSegueTemplatesName(node)) = graph.list("NSArray");
    builder.getNamed(getExternalObjectsName(node)) =
        outside[member.controller].empty() ? noOutside
                                           : graph.dictionary("NSDictionary");
  }

  // The views in the bars, as those of the NIB of a view.
  std::vector<const document::Node *> bars;
  for (const Member &member : archive.members)
    for (const document::Node *part : getViewItems(*member.node))
      bars.push_back(part);
  for (const document::Node *part : bars)
    findConstrained(*part, builder);

  std::vector<resources::Object *> top, childStoryboards;
  Surroundings surroundings;
  surroundings.controller = archive.principal;
  const document::Node *firstResponder = nullptr;
  for (const TopObject &object : archive.topLevel) {
    resources::Object *compiled =
        object.kind == TopObject::OBJECT ? builder.compile(*object.node)
        : object.kind == TopObject::CHILD_PLACEHOLDER
            ? makeStoryboardProxy(graph, TopObject::STORYBOARD)
            : makeStoryboardProxy(graph, object.kind);
    if (!compiled)
      return false;
    if (object.kind == TopObject::CHILD_PLACEHOLDER) {
      childStoryboards.push_back(compiled);
    } else if (object.kind == TopObject::FILES_OWNER) {
      surroundings.owner = compiled;
    } else if (object.kind == TopObject::STORYBOARD) {
      surroundings.storyboard = compiled;
    } else if (object.kind == TopObject::FIRST_RESPONDER && object.node) {
      firstResponder = object.node;
      surroundings.proxies[object.node] = {compiled, false, 0};
    }
    top.push_back(compiled);
  }
  for (size_t i = 1; i < archive.members.size(); ++i)
    if (!builder.compile(*archive.members[i].node))
      return false;

  for (const Member &member : archive.members)
    listItems(*member.node, builder);
  // The templates of the segues, which their controller has.
  for (size_t i = 0; i < archive.members.size(); ++i) {
    const Member &member = archive.members[i];
    // One string for each destination, however many segues lead there.
    std::map<const std::string *, resources::Object *> destinations;
    for (const auto &segue : member.segues) {
      resources::Object *&destination = destinations[segue.second];
      if (!destination && segue.second)
        destination = graph.text("NSString", *segue.second);
      resources::Object *object =
          makeSegueTemplate(*segue.first, destination, builder);
      if (!object)
        return false;
      builder.getNamed(getSegueTemplatesName(*member.node))->append(object);
      // UINibObjectsKey lists them after the controller.
      getNote(*member.node, builder).references.push_back(object);
      surroundings.templates.push_back({segue.first, object, member.node, i});
      surroundings.templatesBySegue[segue.first] = object;
    }
  }
  for (size_t i = 0; i < archive.members.size(); ++i) {
    listToolbarItems(*archive.members[i].node, builder);
    placeItems(*archive.members[i].node, i, surroundings.itemPlaces);
  }
  addChildren(archive, builder);
  for (size_t i = 0; i < archive.members.size(); ++i)
    for (const document::Node *node : others[i])
      builder.getNamed(getKeptObjectsName(*archive.members[i].node))
          ->append(builder.findObject(*node));
  // The proxies of the children are at the top in the reverse of their order.
  for (size_t i = 1; i < archive.members.size(); ++i) {
    const document::Node &node = *archive.members[i].node;
    surroundings.children.push_back(
        {&node, node.getName() == "viewControllerPlaceholder"
                    ? nullptr
                    : childStoryboards[archive.members.size() - 1 - i]});
  }

  // The NIB of a view gets what its proxies stand for from the table of its
  // controller.
  for (const Member &member : archive.members) {
    resources::Object *table =
        builder.getNamed(getExternalObjectsName(*member.node));
    std::vector<std::pair<std::string, resources::Object *>> external;
    for (const document::Node *node : outside[member.controller]) {
      resources::Object *object = builder.findObject(*node);
      const auto segueTemplate = surroundings.templatesBySegue.find(node);
      if (segueTemplate != surroundings.templatesBySegue.end())
        object = segueTemplate->second;
      if (!object) {
        pass.problems.add(*node, "A connection to " +
                                     document::describe(*node) +
                                     " is not supported.");
        return false;
      }
      external.emplace_back(getUpstreamName(external.size() + 1), object);
    }
    // Apple's ibtool writes the entries in the order of the names: 10 before 2.
    std::sort(external.begin(), external.end());
    for (const auto &entry : external)
      table->append(graph.text("NSString", entry.first), entry.second);
  }

  for (const document::Node *part : bars)
    leaveOutGuides(*part, builder);
  for (const Connection &connection : archive.connections)
    checkControllerConnection(connection, controllers, firstResponder,
                              pass.problems);
  Lists lists = {nullptr, nullptr, nullptr};
  lists.connections =
      makeConnections(archive.connections, surroundings, builder);
  return finishArchive(builder, top, lists, /*attributes=*/false, data);
}

} // namespace uikit
