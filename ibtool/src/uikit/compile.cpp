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

#include "uikit/compile.h"

#include <string>
#include <utility>
#include <vector>

#include "common/formats/resources/nib-encoder.h"
#include "document/head.h"
#include "nib/builder.h"
#include "nib/class-rules.h"
#include "uikit/accessibility.h"
#include "uikit/connections.h"
#include "uikit/controllers.h"
#include "uikit/elements.h"
#include "uikit/layout.h"
#include "uikit/proxies.h"
#include "uikit/runtime-attributes.h"
#include "uikit/scene.h"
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

// The object at the top of a NIB. All its empty lists are one object.
// The lists after 'objects' may be null.
resources::Object *makeRoot(resources::Graph &graph,
                            resources::Object &topLevel,
                            resources::Object &objects,
                            resources::Object *connections,
                            resources::Object *traitStorages,
                            resources::Object *keyValuePairs,
                            resources::Object *accessibility) {
  resources::Object *root = graph.make("NSObject", "NSObject");
  resources::Object *nothing = graph.list("NSArray");
  root->setObject("UINibTopLevelObjectsKey", &topLevel);
  root->setObject("UINibObjectsKey", &objects);
  root->setObject("UINibConnectionsKey",
                  connections ? connections : nothing);
  root->setObject("UINibVisibleWindowsKey", nothing);
  root->setObject("UINibAccessibilityConfigurationsKey",
                  accessibility ? accessibility : nothing);
  root->setObject("UINibTraitStorageListsKey",
                  traitStorages ? traitStorages : nothing);
  root->setObject("UINibKeyValuePairsKey",
                  keyValuePairs ? keyValuePairs : nothing);
  root->setInteger("IBUINibLNEVersionKey", 1);
  return root;
}

// The NIB of the view controller, which loads the NIB of its view.
bool makeControllerNib(const nib::Pass &pass, const Scene &scene,
                       util::Bytes &data) {
  const nib::Part part =
      makeControllerPart(*scene.controller, *scene.view);
  nib::Builder builder(pass, part);
  resources::Graph &graph = builder.getGraph();

  resources::Object *owner = makeProxy(graph, "IBFilesOwner");
  resources::Object *responder = makeProxy(graph, "IBFirstResponder");
  resources::Object *storyboard =
      makeProxy(graph, "UIStoryboardPlaceholder");
  resources::Object *controller = builder.compile(*scene.controller);
  if (!controller)
    return false;

  resources::Object *topLevel = graph.list("NSArray");
  resources::Object *objects = graph.list("NSArray");
  for (resources::Object *object :
       {owner, responder, storyboard, controller}) {
    topLevel->append(object);
    objects->append(object);
  }
  resources::Object *connections = graph.list("NSArray");
  connections->append(
      makeOutlet(graph, "storyboard", *controller, *storyboard));
  connections->append(
      makeOutlet(graph, "sceneViewController", *owner, *controller));
  return builder.finish(
      *makeRoot(graph, *topLevel, *objects, connections, nullptr, nullptr, nullptr),
      data);
}

// The views that a constraint of 'node' and below is about. A view is filled
// before the constraints of the views around it are read.
void findConstrained(const document::Node &node, nib::Builder &builder) {
  if (node.getName() == "constraint") {
    std::string first, second, placeholder;
    for (const auto &attribute : node.getAttributes())
      if (attribute.first == "firstItem")
        first = attribute.second;
      else if (attribute.first == "secondItem")
        second = attribute.second;
      else if (attribute.first == "placeholder")
        placeholder = attribute.second;
    const document::Node *list = node.getParent();
    if (placeholder != "YES" && list && list->getParent()) {
      const document::Document &document = builder.getPass().document;
      const document::Node *items[] = {
          first.empty() ? list->getParent() : document.find(first),
          second.empty() ? nullptr : document.find(second)};
      for (const document::Node *item : items)
        if (item)
          builder.setConstrained(*item);
    }
  }
  // A stack view constrains itself and the views that it arranges.
  if (node.getName() == "stackView")
    for (const document::Node *list : node.getChildren())
      if (list->getName() == "subviews" && !list->getChildren().empty()) {
        builder.setConstrained(node);
        for (const document::Node *view : list->getChildren())
          builder.setConstrained(*view);
      }
  for (const document::Node *child : node.getChildren())
    findConstrained(*child, builder);
}

// A safe area that no constraint uses is not in the NIB.
void leaveOutGuides(const document::Node &node, nib::Builder &builder) {
  if (node.getName() == "viewLayoutGuide" && builder.contains(node) &&
      !builder.findObject(node))
    builder.leaveOut(node);
  for (const document::Node *child : node.getChildren())
    leaveOutGuides(*child, builder);
}

bool makeViewNib(const nib::Pass &pass, const document::Node &view,
                 util::Bytes &data) {
  nib::Part part;
  part.roots.push_back(&view);
  nib::Builder builder(pass, part);
  resources::Graph &graph = builder.getGraph();

  resources::Object *owner = makeProxy(graph, "IBFilesOwner");
  resources::Object *responder = makeProxy(graph, "IBFirstResponder");
  resources::Object *viewObject = builder.getObject(view);
  if (!viewObject)
    return false;
  resources::Object *traitStorages = graph.list("NSArray");
  builder.getNamed(TraitStoragesName) = traitStorages;
  findConstrained(view, builder);
  builder.compile(view);
  leaveOutGuides(view, builder);

  resources::Object *topLevel = graph.list("NSArray");
  resources::Object *objects = graph.list("NSArray");
  for (resources::Object *object : {owner, responder, viewObject})
    topLevel->append(object);
  for (resources::Object *object :
       listObjects({owner, responder, viewObject}, builder))
    objects->append(object);

  resources::Object *connections = graph.list("NSArray");
  connections->append(makeOutlet(graph, "view", *owner, *viewObject));
  return builder.finish(
      *makeRoot(graph, *topLevel, *objects, connections,
                traitStorages->getItems().empty() ? nullptr : traitStorages,
                nullptr, nullptr),
      data);
}

// The NIB of a XIB: all of its objects.
bool makeXibNib(const nib::Pass &pass,
                const std::vector<const document::Node *> &objects,
                util::Bytes &data) {
  nib::Part part;
  part.roots = objects;
  nib::Builder builder(pass, part);
  resources::Graph &graph = builder.getGraph();
  resources::Object *traitStorages = graph.list("NSArray");
  builder.getNamed(TraitStoragesName) = traitStorages;
  for (const document::Node *object : objects)
    findConstrained(*object, builder);

  std::vector<resources::Object *> top;
  for (const document::Node *object : objects)
    if (resources::Object *compiled = builder.compile(*object))
      top.push_back(compiled);
  for (const document::Node *object : objects)
    leaveOutGuides(*object, builder);

  resources::Object *connections = makeConnections(builder);
  resources::Object *accessibility = makeAccessibility(builder);
  resources::Object *topLevel = graph.list("NSArray");
  for (resources::Object *object : top)
    topLevel->append(object);
  const std::vector<resources::Object *> all = listObjects(top, builder);
  resources::Object *listed = graph.list("NSArray");
  for (resources::Object *object : all)
    listed->append(object);
  resources::Object *pairs = makeKeyValuePairs(all, builder);
  return builder.finish(
      *makeRoot(graph, *topLevel, *listed,
                connections->getItems().empty() ? nullptr : connections,
                nullptr, pairs->getItems().empty() ? nullptr : pairs,
                accessibility->getItems().empty() ? nullptr : accessibility),
      data);
}

// The frames of all views, which are those of the document.
void readFrames(const document::Node &node, document::Problems &problems,
                nib::Frames &frames) {
  const nib::Element *element =
      nib::findElement(Elements, ElementCount, node.getName());
  if (element && (element->roles & nib::IsView))
    frames.read(node, element->roles & nib::MayBeEmpty, problems);
  for (const document::Node *child : node.getChildren())
    readFrames(*child, problems, frames);
}

// The <objects> of a XIB.
bool readXib(const document::Document &document, document::Problems &problems,
             std::vector<const document::Node *> &objects) {
  document::Reader root(document.getRoot(), problems);
  // The device only decides what the editor shows.
  if (const document::Node *node = root.child("device", "")) {
    document::Reader device(*node, problems);
    for (const char *attribute : {"id", "orientation", "appearance"})
      device.text(attribute, "");
  }
  const document::Node *list = root.child("objects", "");
  if (!list) {
    problems.add("The document has no objects.");
    return false;
  }
  document::Reader all(*list, problems);
  objects = list->getChildren();
  // Every XIB that was measured has one of each, though not always first.
  size_t owners = 0, responders = 0;
  for (const document::Node *object : objects)
    if (object->getName() == "placeholder")
      for (const auto &attribute : object->getAttributes())
        if (attribute.first == "placeholderIdentifier") {
          owners += attribute.second == "IBFilesOwner";
          responders += attribute.second == "IBFirstResponder";
        }
  if (owners != 1 || responders != 1)
    problems.add("Only documents with one File's Owner and one First "
                 "Responder are supported.");
  return true;
}

} // unnamed namespace

bool compile(const document::Document &document, const target::Target &target,
             nib::Result &result, document::Problems &problems) {
  result = nib::Result();

  resources::ClassRules rules;
  std::string error;
  if (!rules.parse(nib::UIKitClassRules, nib::UIKitClassRuleCount, error)) {
    problems.add("Internal error: " + error + ".");
    return false;
  }

  document::Head head;
  if (!document::readHead(document, problems, head))
    return false;
  if (!head.ios) {
    problems.add("This is not a document of iOS.");
    return false;
  }
  if (!head.storyboard) {
    std::vector<const document::Node *> objects;
    if (!readXib(document, problems, objects))
      return false;
    nib::Frames frames;
    for (const document::Node *object : objects) {
      readFrames(*object, problems, frames);
      const nib::Element *element =
          nib::findElement(Elements, ElementCount, object->getName());
      if (element && (element->roles & nib::IsView))
        layOutTopView(document, target, *object, frames, problems);
    }
    const nib::Pass pass = {document,     head,
                            target,       rules,
                            resources::NIB_UIKIT,
                            Elements,     ElementCount,
                            problems,     frames};
    util::Bytes data;
    if (!makeXibNib(pass, objects, data))
      return false;
    result.nibs.push_back(nib::Nib{std::string(), std::move(data)});
    return true;
  }
  Scene scene;
  if (!readScene(document, head, problems, scene))
    return false;

  nib::Frames frames;
  layOut(document, target, *scene.view, problems, frames);
  const nib::Pass pass = {document,     head,
                          target,       rules,
                          resources::NIB_UIKIT,
                          Elements,     ElementCount,
                          problems,     frames};
  const std::string controllerName =
      "UIViewController-" + scene.controller->getID();
  const std::string viewName =
      getViewNibName(*scene.controller, *scene.view);
  util::Bytes controller, view;
  if (!makeViewNib(pass, *scene.view, view) || !problems.empty() ||
      !makeControllerNib(pass, scene, controller))
    return false;

  result.nibs.push_back(nib::Nib{controllerName, std::move(controller)});
  result.nibs.push_back(nib::Nib{viewName, std::move(view)});
  result.info = makeStoryboardInfo(controllerName);
  return true;
}

} // namespace uikit
