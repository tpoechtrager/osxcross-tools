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
#include <string>
#include <tuple>
#include <vector>

#include "uikit/walk.h"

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

struct Entry {
  // Outlets by their label, actions by their events and then the label. Of
  // equal ones the classes of the source and then of the destination decide,
  // as Interface Builder names them, and then their places in the document.
  int64_t events;
  std::string label;
  std::string sourceClass, destinationClass;
  size_t source, destination;
  resources::Object *connector;

  bool operator<(const Entry &other) const {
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
  std::vector<Entry> outlets, actions;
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

void readConnection(const Connection &read, nib::Builder &builder,
                    Connections &connections) {
  document::Problems &problems = builder.getPass().problems;
  const document::Node &source = *read.source;
  resources::Graph &graph = builder.getGraph();
  const bool action = read.kind == Connection::ACTION;
  document::Reader entry(*read.node, problems);
  if (!entry.requireID())
    return;
  const std::string label = entry.text(action ? "selector" : "property", "");
  const document::Node *node = entry.reference("destination");
  resources::Object *destination = node ? builder.findObject(*node) : nullptr;
  if (label.empty() || !destination || node->getName() == "viewLayoutGuide") {
    entry.refuseElement("needs a name and a destination that is a view, a "
                        "constraint or a proxy");
    return;
  }

  if (read.kind == Connection::COLLECTION) {
    const std::string className = entry.text("collectionClass", "");
    if (!className.empty() && className != "NSMutableArray") {
      entry.refuse("collectionClass");
      return;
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
    return;
  }

  Entry connection{0,
                         label,
                         getBuilderClass(source, builder),
                         getBuilderClass(*node, builder),
                         source.getIndex(),
                         node->getIndex(),
                         nullptr};
  // Without the attribute there are no events in the NIB.
  if (action)
    connection.events = entry.choice("eventType", EventTypes, 0);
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

std::vector<Connection> readXibConnections(nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  std::vector<Connection> connections;
  for (const document::Node *node : builder.getNodes()) {
    if (isUnlisted(*node, builder))
      continue;
    // Also an empty list counts as read.
    if (const document::Node *list =
            document::Reader(*node, problems).child("connections", "")) {
      document::Reader(*list, problems);
      readConnectionList(*node, *list, builder.getPass().document, problems,
                         connections);
    }
  }
  return connections;
}

resources::Object *
makeConnections(const std::vector<Connection> &read, nib::Builder &builder) {
  Connections connections;
  for (const Connection &connection : read)
    readConnection(connection, builder, connections);

  resources::Object *list = builder.getGraph().list("NSArray");
  // Apple's ibtool writes several collections in an order that changes from
  // run to run. These follow the document.
  for (const Collection &collection : connections.collections)
    list->append(makeCollection(collection, builder));
  for (std::vector<Entry> *kind :
       {&connections.outlets, &connections.actions}) {
    std::stable_sort(kind->begin(), kind->end());
    for (const Entry &entry : *kind)
      list->append(entry.connector);
  }
  return list;
}

} // namespace uikit
