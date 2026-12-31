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

#include "uikit/connections.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace uikit {

namespace {

const document::Choice EventTypes[] = {
    {"touchDown", 1},
    {"touchDragInside", 4},
    {"touchDragOutside", 8},
    {"touchUpInside", 64},
    {"touchUpOutside", 128},
    {"valueChanged", 4096},
    {"primaryActionTriggered", 8192},
    {"editingDidBegin", 65536},
    {"editingChanged", 131072},
    {"editingDidEnd", 262144},
    {nullptr, 0}};

struct Connection {
  // Outlets by their label, actions by their events and then the label. Of
  // equal ones the classes of the source and then of the destination decide,
  // as Interface Builder names them, and then their places in the document.
  int64_t events;
  std::string label;
  std::string sourceClass, destinationClass;
  size_t source, destination;
  resources::Object *connector;

  bool operator<(const Connection &other) const {
    return std::tie(events, label, sourceClass, destinationClass, source,
                    destination) <
           std::tie(other.events, other.label, other.sourceClass,
                    other.destinationClass, other.source, other.destination);
  }
};

struct Collection {
  const document::Node *source;
  std::string label, className;
  std::vector<resources::Object *> members;
};

struct Connections {
  std::vector<Collection> collections;
  std::vector<Connection> outlets, actions;
};

// Custom classes do not count.
std::string getBuilderClass(const document::Node &node, nib::Builder &builder) {
  if (node.getName() == "placeholder")
    return "IBProxyObject";
  const nib::Element *element = nib::findElement(
      builder.getPass().elements, builder.getPass().elementCount,
      node.getName());
  return std::string("IB") + (element ? element->className : "");
}

void readConnections(const document::Node &source, nib::Builder &builder,
                     Connections &connections) {
  document::Problems &problems = builder.getPass().problems;
  const document::Node *list =
      document::Reader(source, problems).child("connections", "");
  if (!list)
    return;

  resources::Graph &graph = builder.getGraph();
  std::set<std::string> outlets;
  std::set<std::tuple<std::string, int64_t, size_t>> actions;
  bool hasPlainAction = false;
  document::Reader reader(*list, problems);
  for (const document::Node *child : list->getChildren()) {
    const bool action = child->getName() == "action";
    const bool collection = child->getName() == "outletCollection";
    if (!action && !collection && child->getName() != "outlet")
      continue;
    document::Reader entry(*child, problems);
    if (!entry.requireID())
      continue;
    const std::string label =
        entry.text(action ? "selector" : "property", "");
    const document::Node *node = entry.reference("destination");
    resources::Object *destination =
        node ? builder.findObject(*node) : nullptr;
    if (label.empty() || !destination ||
        node->getName() == "viewLayoutGuide") {
      entry.refuseElement("needs a name and a destination that is a view, a "
                          "constraint or a proxy");
      continue;
    }

    if (collection) {
      std::string className = entry.text("collectionClass", "");
      if (!className.empty() && className != "NSMutableArray") {
        entry.refuse("collectionClass");
        continue;
      }
      // Recognizers are added to those of the view with or without it. With a
      // class for the collection it was not measured.
      if (entry.yes("appends") &&
          (label != "gestureRecognizers" || !className.empty()))
        entry.refuse("appends");
      Collection *group = nullptr;
      for (Collection &other : connections.collections)
        if (other.source == &source && other.label == label)
          group = &other;
      if (!group) {
        connections.collections.push_back(
            Collection{&source, label, className, {}});
        group = &connections.collections.back();
      } else if (group->className != className) {
        entry.refuse("collectionClass");
      }
      group->members.push_back(destination);
      continue;
    }

    Connection connection{0,
                          label,
                          getBuilderClass(source, builder),
                          getBuilderClass(*node, builder),
                          source.getIndex(),
                          node->getIndex(),
                          nullptr};
    if (action) {
      // Without the attribute there are no events in the NIB.
      connection.events = entry.choice("eventType", EventTypes, 0);
      // Apple's ibtool keeps only the last one without events.
      if (!connection.events) {
        if (hasPlainAction)
          entry.refuseElement("is a second action of one object without an "
                              "event type, which is not supported");
        hasPlainAction = true;
      }
      if (!actions
               .insert(std::make_tuple(label, connection.events,
                                       node->getIndex()))
               .second)
        entry.refuseElement("repeats an action, which is not supported");
    } else if (!outlets.insert(label).second) {
      entry.refuseElement("is a second outlet \"" + label +
                          "\" of one object, which is not supported");
    }

    connection.connector = graph.make(
        action ? "UIRuntimeEventConnection" : "UIRuntimeOutletConnection",
        action ? "UIRuntimeEventConnection" : "UIRuntimeOutletConnection");
    connection.connector->setObject("UILabel", graph.text("NSString", label));
    connection.connector->setObject("UISource", builder.getObject(source));
    connection.connector->setObject("UIDestination", destination);
    if (connection.events)
      connection.connector->setInteger("UIEventMask", connection.events);
    (action ? connections.actions : connections.outlets).push_back(connection);
  }

  for (const Collection &group : connections.collections)
    if (group.source == &source && outlets.count(group.label))
      reader.refuseElement("has an outlet and an outlet collection \"" +
                           group.label + "\", which is not supported");
}

resources::Object *makeCollection(const Collection &collection,
                                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *members = graph.list("NSMutableArray");
  for (resources::Object *member : collection.members)
    members->append(member);
  resources::Object *connector =
      graph.make("UIRuntimeOutletCollectionConnection",
                 "UIRuntimeOutletCollectionConnection");
  connector->setObject("UILabel", graph.text("NSString", collection.label));
  connector->setObject("UISource", builder.getObject(*collection.source));
  connector->setObject("UIDestination", members);
  connector->setObject(
      "runtimeCollectionClassName",
      graph.text("NSString", collection.className.empty()
                                 ? "NSArray"
                                 : collection.className));
  // A view adds its recognizers to those that it already has.
  connector->setBoolean("addsContentToExistingCollection",
                        collection.className.empty() &&
                            collection.label == "gestureRecognizers");
  return connector;
}

} // unnamed namespace

resources::Object *makeConnections(nib::Builder &builder) {
  Connections connections;
  for (const document::Node *node : builder.getNodes())
    readConnections(*node, builder, connections);

  resources::Object *list = builder.getGraph().list("NSArray");
  // Apple's ibtool writes several collections in an order that changes from
  // run to run.
  if (connections.collections.size() > 1)
    builder.getPass().problems.add(
        "More than one outlet collection is not supported.");
  else
    for (const Collection &collection : connections.collections)
      list->append(makeCollection(collection, builder));
  for (std::vector<Connection> *kind :
       {&connections.outlets, &connections.actions}) {
    std::stable_sort(kind->begin(), kind->end());
    for (const Connection &connection : *kind)
      list->append(connection.connector);
  }
  return list;
}

} // namespace uikit
