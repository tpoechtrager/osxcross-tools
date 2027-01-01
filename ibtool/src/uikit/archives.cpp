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
#include <string>
#include <vector>

#include "uikit/accessibility.h"
#include "uikit/cells.h"
#include "uikit/connections.h"
#include "uikit/constraints.h"
#include "uikit/controllers.h"
#include "uikit/proxies.h"
#include "uikit/runtime-attributes.h"
#include "uikit/segues.h"
#include "uikit/size-classes.h"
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
  resources::Object *none = graph.list("NSArray");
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

std::string getUpstreamName(size_t number) {
  return "UpstreamPlaceholder-" + std::to_string(number);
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
void checkControllerConnection(const Connection &connection,
                               const Archive &archive,
                               const document::Node *firstResponder,
                               document::Problems &problems) {
  checkConnection(connection, problems);
  const bool ofController = connection.source == archive.principal;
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
// view of a controller, which has proxies for 'outside' in this order.
bool makeObjectNib(const nib::Pass &pass, const nib::Part &part,
                   const Archive *viewArchive,
                   const std::vector<const document::Node *> &outside,
                   util::Bytes &data) {
  const document::Node *controllerView =
      viewArchive ? viewArchive->principal : nullptr;
  nib::Builder builder(pass, part);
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
    readSizeClasses(*root, controllerView != nullptr, builder);
    findConstrained(*root, builder);
  }
  std::vector<resources::Object *> top;
  Surroundings surroundings;
  surroundings.view = controllerView;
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
    else if (controllerView)
      return false;
  }
  for (const document::Node *root : part.roots)
    leaveOutGuides(*root, builder);

  if (viewArchive)
    for (const Connection &connection : viewArchive->connections)
      checkConnection(connection, pass.problems);
  lists.connections = makeConnections(viewArchive ? viewArchive->connections
                                                  : readXibConnections(builder),
                                      surroundings, builder);
  // Only an end of a connection has a number.
  if (viewArchive && outside.size() != viewArchive->outside.size())
    pass.problems.add(*controllerView,
                      "A connection of this view is not supported.");
  lists.accessibility = makeAccessibility(builder);
  // Their order is that of the views in a XIB, but not always in the view of a
  // controller.
  if (controllerView && lists.accessibility->getItems().size() > 1)
    pass.problems.add(*controllerView,
                      "More than one view with accessibility in the view of "
                      "a controller is not supported.");
  addSizeClasses(part.roots, builder, *lists.traitStorages);
  return finishArchive(builder, top, lists, /*attributes=*/true, data);
}

} // unnamed namespace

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
  nib::Part part;
  part.roots = archive.part.roots;
  return makeObjectNib(pass, part, &archive, outside, data);
}

bool makeControllerNib(const nib::Pass &pass, const Archive &archive,
                       const std::vector<const document::Node *> &outside,
                       util::Bytes &data) {
  nib::Builder builder(pass, archive.part);
  resources::Graph &graph = builder.getGraph();

  // The objects beside the controller, which it keeps in the order of the
  // document.
  std::vector<const document::Node *> others;
  for (const TopObject &object : archive.topLevel)
    if (object.kind == TopObject::OBJECT && object.node != archive.principal)
      others.push_back(object.node);
  std::sort(others.begin(), others.end(),
            [](const document::Node *first, const document::Node *second) {
              return first->getIndex() < second->getIndex();
            });
  resources::Object *kept = nullptr;
  if (!others.empty())
    builder.getNamed(getKeptObjectsName(*archive.principal)) = kept =
        graph.list("NSArray");

  std::vector<resources::Object *> top;
  Surroundings surroundings;
  surroundings.controller = archive.principal;
  // Only whether there is an object counts.
  if (archive.created)
    builder.getNamed(getCreatedName(*archive.principal)) =
        graph.list("NSArray");
  // The templates of the segues, which the controller has.
  if (!archive.segues.empty()) {
    resources::Object *templates = graph.list("NSArray");
    builder.getNamed(getSegueTemplatesName(*archive.principal)) = templates;
    // One string for each destination, however many segues lead there.
    std::map<const std::string *, resources::Object *> destinations;
    for (const auto &segue : archive.segues) {
      resources::Object *&destination = destinations[segue.second];
      if (!destination && segue.second)
        destination = graph.text("NSString", *segue.second);
      resources::Object *object =
          makeSegueTemplate(*segue.first, destination, builder);
      if (!object)
        return false;
      templates->append(object);
      // UINibObjectsKey lists them after the controller.
      getNote(*archive.principal, builder).references.push_back(object);
      surroundings.templates.emplace_back(segue.first, object);
      surroundings.templatesBySegue[segue.first] = object;
    }
  }
  const document::Node *firstResponder = nullptr;
  for (const TopObject &object : archive.topLevel) {
    if (object.kind == TopObject::CHILD_PLACEHOLDER) {
      pass.problems.add(*object.node, "The NIB of a view controller with "
                                      "children is not supported.");
      return false;
    }
    resources::Object *compiled =
        object.kind == TopObject::OBJECT
            ? builder.compile(*object.node)
            : makeStoryboardProxy(graph, object.kind);
    if (!compiled)
      return false;
    if (object.kind == TopObject::FILES_OWNER) {
      surroundings.owner = compiled;
    } else if (object.kind == TopObject::STORYBOARD) {
      surroundings.storyboard = compiled;
    } else if (object.kind == TopObject::FIRST_RESPONDER && object.node) {
      firstResponder = object.node;
      surroundings.proxies[object.node] = {compiled, false, 0};
    }
    top.push_back(compiled);
  }
  for (const document::Node *node : others)
    kept->append(builder.findObject(*node));

  // The NIB of the view gets what its proxies stand for from this table.
  resources::Object *table =
      builder.getNamed(getExternalObjectsName(*archive.principal));
  size_t upstream = 0;
  for (const document::Node *node : outside) {
    resources::Object *object = builder.findObject(*node);
    const auto segueTemplate = surroundings.templatesBySegue.find(node);
    if (segueTemplate != surroundings.templatesBySegue.end())
      object = segueTemplate->second;
    if (!table || !object) {
      pass.problems.add(*node, "A connection to " + document::describe(*node) +
                                   " is not supported.");
      return false;
    }
    table->append(graph.text("NSString", getUpstreamName(++upstream)), object);
  }

  for (const Connection &connection : archive.connections)
    checkControllerConnection(connection, archive, firstResponder,
                              pass.problems);
  Lists lists = {nullptr, nullptr, nullptr};
  lists.connections =
      makeConnections(archive.connections, surroundings, builder);
  return finishArchive(builder, top, lists, /*attributes=*/false, data);
}

} // namespace uikit
