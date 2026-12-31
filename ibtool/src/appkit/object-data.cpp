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

#include "appkit/object-data.h"

#include "appkit/connections.h"
#include "appkit/inspector-connectors.h"

namespace appkit {

namespace {

resources::Object *
makeArray(resources::Graph &graph, const char *className,
          const std::vector<resources::Object *> &items) {
  resources::Object *array = graph.list(className);
  for (resources::Object *item : items)
    array->append(item);
  return array;
}

} // unnamed namespace

resources::Object *makeRoot(resources::Graph &graph, const ObjectData &data) {
  // The numbers of the File's Owner, the objects and the connectors, from 1
  // on.
  std::vector<resources::Object *> keys(1, data.owner);
  keys.insert(keys.end(), data.objects.begin(), data.objects.end());
  keys.insert(keys.end(), data.connectors.begin(), data.connectors.end());

  resources::Object *root = graph.make("NSObject", "NSObject");
  std::vector<resources::Object *> numbers;
  const size_t unbound = keys.size() - data.bindings;
  for (size_t i = 0; i < keys.size(); ++i)
    numbers.push_back(graph.integer(static_cast<int64_t>(
        i < unbound ? i + 1 : i + 1 + data.accessibility.size())));
  std::vector<resources::Object *> parents;
  for (resources::Object *parent : data.parents)
    parents.push_back(parent ? parent : data.owner);

  resources::Object *objectData =
      graph.make("NSIBObjectData", "NSIBObjectData");
  objectData->setObject("NSRoot", data.owner);
  objectData->setObject(
      "NSVisibleWindows",
      makeArray(graph, "NSMutableSet", data.visibleWindows));
  std::vector<resources::Object *> connections = data.early;
  connections.insert(connections.end(), data.connectors.begin(),
                     data.connectors.end());
  objectData->setObject("NSConnections",
                        makeArray(graph, "NSMutableArray", connections));
  objectData->setObject("NSObjectsKeys",
                        makeArray(graph, "NSArray", data.objects));
  objectData->setObject("NSObjectsValues",
                        makeArray(graph, "NSArray", parents));
  objectData->setObject("NSOidsKeys", makeArray(graph, "NSArray", keys));
  objectData->setObject("NSOidsValues",
                        makeArray(graph, "NSArray", numbers));
  objectData->setObject(
      "NSAccessibilityConnectors",
      makeArray(graph, "NSMutableArray", data.accessibility));
  if (data.accessibility.empty()) {
    resources::Object *none =
        data.emptyArray ? data.emptyArray : graph.list("NSArray");
    objectData->setObject("NSAccessibilityOidsKeys", none);
    objectData->setObject("NSAccessibilityOidsValues", none);
  } else {
    std::vector<resources::Object *> later;
    for (size_t i = 0; i < data.accessibility.size(); ++i)
      later.push_back(graph.integer(static_cast<int64_t>(unbound + i) + 1));
    objectData->setObject("NSAccessibilityOidsKeys",
                          makeArray(graph, "NSArray", data.accessibility));
    objectData->setObject("NSAccessibilityOidsValues",
                          makeArray(graph, "NSArray", later));
  }

  root->setObject("IB.objectdata", objectData);
  root->setInteger("IB.systemFontUpdateVersion", 1);
  return root;
}

void addObject(const document::Node &node, nib::Builder &builder,
               ObjectData &data) {
  data.objects.push_back(builder.findObject(node));
  data.parents.push_back(builder.getParent(node));
}

resources::Object *makeStandIn(nib::Builder &builder, const char *className) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *object = graph.make("NSCustomObject", "NSCustomObject");
  object->setObject("NSClassName", graph.text("NSString", className));
  return object;
}

bool writeNib(nib::Builder &builder, const document::Node *firstResponder,
              const std::function<void(ObjectData &)> &collect,
              util::Bytes &bytes) {
  ObjectData data;
  data.visibleWindows = builder.getVisibleWindows();
  data.emptyArray = builder.getNamed("emptyArray");
  data.early = makeEarlyConnectors(builder);
  data.connectors = makeConnectors(builder, firstResponder, data.bindings);
  data.accessibility = makeAccessibilityConnectors(builder);
  collect(data);
  if (!builder.getPass().problems.empty() || !data.owner)
    return false;
  return builder.finish(*makeRoot(builder.getGraph(), data), bytes);
}

} // namespace appkit
