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

#include "common/formats/resources/nib-encoder.h"
#include "document/head.h"
#include "nib/builder.h"
#include "nib/class-rules.h"
#include "uikit/elements.h"
#include "uikit/scene.h"

namespace uikit {

namespace {

resources::Object *makeProxy(resources::Graph &graph, const char *name) {
  resources::Object *proxy = graph.make("UIProxyObject", "UIProxyObject");
  proxy->setObject("UIProxiedObjectIdentifier",
                   graph.text("NSString", name));
  return proxy;
}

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

// The object at the top of a NIB. 'traitStorages' may be null.
resources::Object *makeRoot(resources::Graph &graph,
                            resources::Object &topLevel,
                            resources::Object &objects,
                            resources::Object &connections,
                            resources::Object *traitStorages) {
  resources::Object *root = graph.make("NSObject", "NSObject");
  resources::Object *nothing = graph.list("NSArray");
  root->setObject("UINibTopLevelObjectsKey", &topLevel);
  root->setObject("UINibObjectsKey", &objects);
  root->setObject("UINibConnectionsKey", &connections);
  root->setObject("UINibVisibleWindowsKey", nothing);
  root->setObject("UINibAccessibilityConfigurationsKey", nothing);
  root->setObject("UINibTraitStorageListsKey",
                  traitStorages ? traitStorages : nothing);
  root->setObject("UINibKeyValuePairsKey", nothing);
  root->setInteger("IBUINibLNEVersionKey", 1);
  return root;
}

// The NIB of the view controller, which loads the NIB of its view.
bool makeControllerNib(const nib::Pass &pass, const std::string &viewNib,
                       util::Bytes &data) {
  resources::Graph graph(pass.rules);
  resources::Object *owner = makeProxy(graph, "IBFilesOwner");
  resources::Object *responder = makeProxy(graph, "IBFirstResponder");
  resources::Object *storyboard =
      makeProxy(graph, "UIStoryboardPlaceholder");

  resources::Object *controller =
      graph.make("UIClassSwapper", "UIViewController");
  controller->setObject("UIExternalObjectsTableForViewLoading",
                        graph.dictionary("NSDictionary"));
  controller->setObject("UINibName", graph.text("NSString", viewNib));
  resources::Object *className =
      graph.text("NSString", "UIViewController");
  controller->setObject("UIClassName", className);
  controller->setObject("UIOriginalClassName", className);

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

  std::string error;
  if (resources::encodeNib(
          graph,
          *makeRoot(graph, *topLevel, *objects, *connections, nullptr),
          pass.variant, data, error))
    return true;
  pass.problems.add("Internal error: " + error + ".");
  return false;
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
  resources::Object *topLevel = graph.list("NSArray");
  resources::Object *objects = graph.list("NSArray");
  for (resources::Object *object : {owner, responder, viewObject}) {
    topLevel->append(object);
    objects->append(object);
  }
  builder.getNamed(ObjectsName) = objects;
  resources::Object *traitStorages = graph.list("NSArray");
  builder.getNamed(TraitStoragesName) = traitStorages;
  builder.compile(view);

  resources::Object *connections = graph.list("NSArray");
  connections->append(makeOutlet(graph, "view", *owner, *viewObject));
  return builder.finish(
      *makeRoot(graph, *topLevel, *objects, *connections,
                traitStorages->getItems().empty() ? nullptr : traitStorages),
      data);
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
    problems.add("XIB documents of iOS are not supported yet.");
    return false;
  }
  Scene scene;
  if (!readScene(document, head, problems, scene))
    return false;

  const nib::Pass pass = {document,     head,
                          target,       rules,
                          resources::NIB_UIKIT,
                          Elements,     ElementCount,
                          problems};
  const std::string controllerName =
      "UIViewController-" + scene.controller->getID();
  const std::string viewName =
      scene.controller->getID() + "-view-" + scene.view->getID();
  util::Bytes controller, view;
  if (!makeViewNib(pass, *scene.view, view) || !problems.empty() ||
      !makeControllerNib(pass, viewName, controller))
    return false;

  result.nibs.push_back(nib::Nib{controllerName, std::move(controller)});
  result.nibs.push_back(nib::Nib{viewName, std::move(view)});
  result.info = makeStoryboardInfo(controllerName);
  return true;
}

} // namespace uikit
