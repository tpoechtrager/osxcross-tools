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

// The places of the proxies, before that of any node: the owner, then the
// others by their numbers.
const int64_t ProxyPlaces = 1000000;
const int64_t OwnerPlace = -2 * ProxyPlaces;

struct Entry {
  // Outlets by their label, actions by their events and then the label. Of
  // equal ones the classes of the source and then of the destination decide,
  // as Interface Builder names them, and then their places in the document.
  int64_t events;
  std::string label;
  std::string sourceClass, destinationClass;
  int64_t source, destination; // places in the document, proxies before them
  resources::Object *connector;
  // The source is not a view that 'viewPlaces' has.
  bool unplaced;

  // All but the places decides between these.
  bool equalsUpToPlaces(const Entry &other) const {
    return std::tie(events, label, sourceClass, destinationClass) ==
           std::tie(other.events, other.label, other.sourceClass,
                    other.destinationClass);
  }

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
  // The places of the views in the NIB of a view of a storyboard, else empty.
  std::map<const document::Node *, int64_t> viewPlaces;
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

// One end of a connection.
struct End {
  resources::Object *object;
  std::string builderClass;
  int64_t place;
};

End findEnd(const document::Node &node, const Surroundings &surroundings,
            nib::Builder &builder) {
  const auto proxy = surroundings.proxies.find(&node);
  if (proxy != surroundings.proxies.end())
    return End{proxy->second.object, "IBProxyObject",
               int64_t(proxy->second.number) - ProxyPlaces};
  return End{builder.findObject(node), getBuilderClass(node, builder),
             int64_t(node.getIndex())};
}

// Apple's ibtool has equal connections of the views of a storyboard in this
// order: the root view, then the subviews of one view after the other, each
// time of the view that was met last.
std::map<const document::Node *, int64_t>
placeViews(const document::Node &view) {
  std::map<const document::Node *, int64_t> places{{&view, 0}};
  std::vector<const document::Node *> pending{&view};
  const auto place = [&](const document::Node *node) {
    places.emplace(node, int64_t(places.size()));
    pending.push_back(node);
  };
  while (!pending.empty()) {
    const document::Node *node = pending.back();
    pending.pop_back();
    for (const document::Node *child : node->getChildren())
      if (child->getName() == "subviews")
        for (const document::Node *subview : child->getChildren())
          place(subview);
      else if (child->getKey() == "contentView")
        place(child);
  }
  return places;
}

void readConnection(const Connection &read, const Surroundings &surroundings,
                    nib::Builder &builder, Connections &connections) {
  document::Problems &problems = builder.getPass().problems;
  const document::Node &source = *read.source;
  resources::Graph &graph = builder.getGraph();
  const bool action = read.kind == Connection::ACTION;
  document::Reader entry(*read.node, problems);
  if (!entry.requireID())
    return;
  const std::string label = entry.text(action ? "selector" : "property", "");
  const document::Node *node = entry.reference("destination");
  const End to = node ? findEnd(*node, surroundings, builder)
                      : End{nullptr, std::string(), 0};
  resources::Object *destination = to.object;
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

  const End from = findEnd(source, surroundings, builder);
  Entry connection{0,           label,    from.builderClass, to.builderClass,
                   from.place, to.place, nullptr,           false};
  if (!connections.viewPlaces.empty() && !surroundings.proxies.count(&source)) {
    const auto place = connections.viewPlaces.find(&source);
    if (place != connections.viewPlaces.end())
      connection.source = place->second;
    else
      connection.unplaced = true;
  }
  // Without the attribute there are no events in the NIB.
  if (action)
    connection.events = entry.choice("eventType", EventTypes, 0);
  connection.connector = graph.make(
      action ? "UIRuntimeEventConnection" : "UIRuntimeOutletConnection",
      action ? "UIRuntimeEventConnection" : "UIRuntimeOutletConnection");
  connection.connector->setObject("UILabel", graph.text("NSString", label));
  connection.connector->setObject("UISource", from.object);
  connection.connector->setObject("UIDestination", destination);
  if (connection.events)
    connection.connector->setInteger("UIEventMask", connection.events);
  (action ? connections.actions : connections.outlets).push_back(connection);
}

resources::Object *makeCollection(const Collection &collection,
                                  const Surroundings &surroundings,
                                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *members = graph.list("NSMutableArray");
  for (resources::Object *member : collection.members)
    members->append(member);
  resources::Object *connector =
      graph.make("UIRuntimeOutletCollectionConnection",
                 "UIRuntimeOutletCollectionConnection");
  connector->setObject("UILabel", graph.text("NSString", collection.label));
  connector->setObject(
      "UISource",
      findEnd(*collection.source, surroundings, builder).object);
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
makeConnections(const std::vector<Connection> &read,
                const Surroundings &surroundings, nib::Builder &builder) {
  Connections connections;
  if (surroundings.view) {
    resources::Graph &graph = builder.getGraph();
    const End to = findEnd(*surroundings.view, surroundings, builder);
    Entry own{0,          "view",   "IBProxyObject", to.builderClass,
              OwnerPlace, to.place, nullptr,         false};
    own.connector = graph.make("UIRuntimeOutletConnection",
                               "UIRuntimeOutletConnection");
    own.connector->setObject("UILabel", graph.text("NSString", own.label));
    own.connector->setObject("UISource", surroundings.owner);
    own.connector->setObject("UIDestination", to.object);
    connections.outlets.push_back(own);
  }
  if (surroundings.view)
    connections.viewPlaces = placeViews(*surroundings.view);
  std::set<const document::Node *> listed;
  for (const Connection &connection : read) {
    const document::Node &source = *connection.source;
    // A storyboard has connections of every element, also of those that
    // become no object. Those stay unread.
    if (!findEnd(source, surroundings, builder).object) {
      builder.getPass().problems.add(
          *connection.node,
          document::describe(*connection.node) + " is a connection of " +
              document::describe(source) +
              ", which has no object in the NIB.");
      continue;
    }
    // Its list counts as read with it.
    if (listed.insert(&source).second)
      if (const document::Node *list =
              document::Reader(source, builder.getPass().problems)
                  .child("connections", ""))
        document::Reader(*list, builder.getPass().problems);
    readConnection(connection, surroundings, builder, connections);
  }

  resources::Object *list = builder.getGraph().list("NSArray");
  // Apple's ibtool writes several collections in an order that changes from
  // run to run. These follow the document.
  for (const Collection &collection : connections.collections)
    list->append(makeCollection(collection, surroundings, builder));
  for (std::vector<Entry> *kind :
       {&connections.outlets, &connections.actions}) {
    std::stable_sort(kind->begin(), kind->end());
    if (surroundings.view)
      for (size_t i = 1; i < kind->size(); ++i)
        if (((*kind)[i - 1].unplaced || (*kind)[i].unplaced) &&
            (*kind)[i].equalsUpToPlaces((*kind)[i - 1]))
          builder.getPass().problems.add(
              *surroundings.view,
              "Connections \"" + (*kind)[i].label +
                  "\" of equal objects that are not views are not supported.");
    for (const Entry &entry : *kind)
      list->append(entry.connector);
  }
  return list;
}

} // namespace uikit
