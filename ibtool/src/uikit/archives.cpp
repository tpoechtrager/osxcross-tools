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
  resources::Object *owner = nullptr, *view = nullptr;
  for (const TopObject &object : objects) {
    if (object.kind != TopObject::OBJECT) {
      top.push_back(makeStoryboardProxy(graph, object.kind));
      if (object.kind == TopObject::FILES_OWNER)
        owner = top.back();
      continue;
    }
    resources::Object *compiled = builder.compile(*object.node);
    if (object.node == controllerView)
      view = compiled;
    if (compiled)
      top.push_back(compiled);
    else if (controllerView)
      return false;
  }
  for (const document::Node *root : part.roots)
    leaveOutGuides(*root, builder);

  // The connections of the document were not built for the view of a
  // controller.
  if (controllerView) {
    lists.connections = graph.list("NSArray");
    lists.connections->append(makeOutlet(graph, "view", *owner, *view));
  } else {
    lists.connections = makeConnections(readXibConnections(builder), builder);
  }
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
                       util::Bytes &data) {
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

  Lists lists = {graph.list("NSArray"), nullptr, nullptr};
  lists.connections->append(
      makeOutlet(graph, "storyboard", *controller, *storyboard));
  lists.connections->append(
      makeOutlet(graph, "sceneViewController", *owner, *controller));
  return finishArchive(builder, top, lists, /*attributes=*/false, data);
}

} // namespace uikit
