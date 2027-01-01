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

#include <string>

#include "uikit/accessibility.h"
#include "uikit/cells.h"
#include "uikit/connections.h"
#include "uikit/constraints.h"
#include "uikit/controllers.h"
#include "uikit/proxies.h"
#include "uikit/runtime-attributes.h"
#include "uikit/size-classes.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

resources::Object *makeOutlet(resources::Graph &graph, const char *label,
                              resources::Object &source,
                              resources::Object &destination) {
  resources::Object *outlet = graph.make("UIRuntimeOutletConnection",
                                         "UIRuntimeOutletConnection");
  outlet->setObject("UILabel", graph.text("NSString", label));
  outlet->setObject("UISource", &source);
  outlet->setObject("UIDestination", &destination);
  return outlet;
}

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
  if (connection.source == connection.destination)
    problems.add(*connection.node,
                 document::describe(*connection.node) +
                     " connects an object to itself, which is not supported.");
  else if (connection.kind == Connection::SEGUE)
    problems.add(*connection.node,
                 document::describe(*connection.node) + " is not supported.");
}

// The NIB of these views and objects: all of a XIB, or with 'viewArchive' the
// view of a controller.
bool makeObjectNib(const nib::Pass &pass, const nib::Part &part,
                   const Archive *viewArchive, util::Bytes &data) {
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
  int upstream = 0;
  for (const TopObject &object : objects) {
    // The First Responder comes before the outside objects.
    if (object.kind == TopObject::UPSTREAM) {
      ++upstream;
      top.push_back(makeProxy(graph, getUpstreamName(upstream)));
      surroundings.proxies[object.node] = {top.back(), upstream};
      continue;
    }
    if (object.kind != TopObject::OBJECT) {
      top.push_back(makeStoryboardProxy(graph, object.kind));
      if (object.kind == TopObject::FILES_OWNER)
        surroundings.owner = top.back();
      else if (object.node)
        surroundings.proxies[object.node] = {top.back(), 0};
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
  return makeObjectNib(pass, part, nullptr, data);
}

bool makeViewNib(const nib::Pass &pass, const Archive &archive,
                 util::Bytes &data) {
  nib::Part part;
  part.roots = archive.part.roots;
  return makeObjectNib(pass, part, &archive, data);
}

bool makeControllerNib(const nib::Pass &pass, const Archive &archive,
                       const Archive &viewArchive, util::Bytes &data) {
  // Apple's ibtool drops an outlet of a controller to the First Responder and
  // crashes on one to itself. Others have no object that is in this NIB.
  for (const Connection &connection : archive.connections)
    pass.problems.add(*connection.node,
                      document::describe(*connection.node) +
                          " between a view controller and no view is not "
                          "supported.");
  nib::Builder builder(pass, archive.part);
  resources::Graph &graph = builder.getGraph();

  std::vector<resources::Object *> top;
  resources::Object *owner = nullptr, *storyboard = nullptr;
  resources::Object *controller = nullptr;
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
    if (object.kind == TopObject::FILES_OWNER)
      owner = compiled;
    else if (object.kind == TopObject::STORYBOARD)
      storyboard = compiled;
    else if (object.node == archive.principal)
      controller = compiled;
    top.push_back(compiled);
  }

  // The NIB of the view gets what its proxies stand for from this table.
  resources::Object *table =
      builder.getNamed(getExternalObjectsName(*archive.principal));
  size_t upstream = 0;
  for (const document::Node *node : viewArchive.outside) {
    resources::Object *object = builder.findObject(*node);
    if (!table || !object) {
      pass.problems.add(*node, "A connection to " + document::describe(*node) +
                                   " is not supported.");
      return false;
    }
    table->append(graph.text("NSString", getUpstreamName(++upstream)), object);
  }

  Lists lists = {graph.list("NSArray"), nullptr, nullptr};
  lists.connections->append(
      makeOutlet(graph, "storyboard", *controller, *storyboard));
  lists.connections->append(
      makeOutlet(graph, "sceneViewController", *owner, *controller));
  return finishArchive(builder, top, lists, /*attributes=*/false, data);
}

} // namespace uikit
