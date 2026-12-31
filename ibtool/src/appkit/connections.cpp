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

#include "appkit/connections.h"
#include "appkit/views.h"

#include <algorithm>
#include <set>
#include <string>
#include <tuple>

namespace appkit {

namespace {

// The kinds of connections, in the order of the archive.
enum Kind { ATTRIBUTE, OUTLET, ACTION };

struct Connection {
  Kind kind;
  // Ids that are numbers come first, by their value; the others by bytes.
  bool named;
  int64_t number;
  std::string source;
  std::string label; // of outlets
  resources::Object *connector;

  bool operator<(const Connection &other) const {
    return std::tie(kind, named, number, source, label) <
           std::tie(other.kind, other.named, other.number, other.source,
                    other.label);
  }
};

void setSource(Connection &connection, const std::string &id) {
  connection.named = !document::parseInteger(id, connection.number);
  if (connection.named)
    connection.number = 0;
  connection.source = id;
}

resources::Object *makeOutlet(document::Reader &reader,
                              const document::Node &source,
                              std::string &label, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  label = reader.text("property", "");
  const document::Node *node = reader.reference("destination");
  resources::Object *destination =
      node ? builder.getObject(*node) : nullptr;
  if (label.empty() || !destination) {
    reader.refuseElement("needs a property and a destination that is an "
                         "object of the document");
    return nullptr;
  }
  resources::Object *connector =
      graph.make("NSNibOutletConnector", "NSNibOutletConnector");
  connector->setObject("NSSource", builder.getObject(source));
  connector->setObject("NSDestination", destination);
  connector->setObject("NSLabel", graph.text("NSString", label));
  connector->setObject("NSChildControllerCreationSelectorName", nullptr);
  return connector;
}

resources::Object *makeAction(document::Reader &reader,
                              const document::Node &source,
                              const document::Node *firstResponder,
                              nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const nib::Element *element = nib::findElement(
      builder.getPass().elements, builder.getPass().elementCount,
      source.getName());
  if (!element || !(element->roles & nib::SendsActions)) {
    reader.refuseElement("of this element is not supported");
    return nullptr;
  }
  const std::string selector = reader.text("selector", "");
  const document::Node *node = reader.reference("target");
  resources::Object *destination =
      node && node != firstResponder ? builder.getObject(*node) : nullptr;
  if (selector.empty() || !node || (node != firstResponder && !destination)) {
    reader.refuseElement("needs a selector and a target that is an object of "
                         "the document");
    return nullptr;
  }
  resources::Object *connector =
      graph.make("NSNibControlConnector", "NSNibControlConnector");
  connector->setObject("NSSource", builder.getObject(source));
  if (destination)
    connector->setObject("NSDestination", destination);
  connector->setObject("NSLabel", graph.text("NSString", selector));
  return connector;
}

// Apple's ibtool sets this flag of a box at runtime.
resources::Object *makeBoxAttribute(const document::Node &box,
                                    nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *connector =
      graph.make("NSIBUserDefinedRuntimeAttributesConnector",
                 "NSIBUserDefinedRuntimeAttributesConnector");
  connector->setObject("NSObject", builder.getObject(box));
  resources::Object *values = graph.list("NSArray");
  values->append(graph.boolean(false));
  connector->setObject("NSValues", values);
  resources::Object *paths = graph.list("NSArray");
  paths->append(graph.text("NSString", "autoresizesSubviews"));
  connector->setObject("NSKeyPaths", paths);
  return connector;
}

void readConnections(const document::Node &source,
                     const document::Node *firstResponder,
                     std::vector<Connection> &connections,
                     nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  if (source.getName() == "box" && builder.getObject(source) &&
      !document::Reader(source, problems).flag("autoresizesSubviews", true)) {
    Connection connection{ATTRIBUTE, false, 0, "", "",
                          makeBoxAttribute(source, builder)};
    setSource(connection, source.getID());
    connections.push_back(connection);
  }
  const document::Node *list =
      document::Reader(source, problems).child("connections", "");
  if (!list)
    return;

  // Apple's tool keeps only the last action of an object and the last outlet
  // of a property.
  bool hasAction = false;
  std::set<std::string> properties;
  document::Reader reader(*list, problems);
  for (const document::Node *child : list->getChildren()) {
    const bool action = child->getName() == "action";
    if (!action && child->getName() != "outlet")
      continue;
    document::Reader entry(*child, problems);
    // Apple's ibtool drops one without an id.
    if (!entry.requireID())
      continue;
    Connection connection{action ? ACTION : OUTLET, false, 0, "", "",
                          nullptr};
    setSource(connection, source.getID());
    connection.connector =
        action ? makeAction(entry, source, firstResponder, builder)
               : makeOutlet(entry, source, connection.label, builder);
    if (!connection.connector)
      continue;
    if (action ? hasAction : !properties.insert(connection.label).second)
      entry.refuseElement("is a second " +
                          (action ? std::string("action")
                                  : "outlet \"" + connection.label + "\"") +
                          " of one object, which is not supported");
    hasAction = hasAction || action;
    connections.push_back(connection);
  }
}

} // unnamed namespace

std::vector<resources::Object *>
makeConnectors(nib::Builder &builder, const document::Node *firstResponder) {
  std::vector<Connection> connections;
  for (const document::Node *node : builder.getNodes())
    readConnections(*node, firstResponder, connections, builder);
  std::stable_sort(connections.begin(), connections.end());

  std::vector<resources::Object *> connectors;
  for (const Connection &connection : connections)
    connectors.push_back(connection.connector);
  return connectors;
}

std::vector<resources::Object *> makeEarlyConnectors(nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  std::vector<resources::Object *> connectors;
  for (const document::Node *node : builder.getNodes()) {
    if (node->getName() != "stackView" || !builder.getObject(*node) ||
        getStackedViews(*node).empty())
      continue;
    if (!connectors.empty()) {
      builder.getPass().problems.add(
          *node, document::describe(*node) +
                     " after another stack view with views is not supported.");
      continue;
    }
    // The priority says how deep the stack view is.
    int depth = 0;
    for (const document::Node *at = node->getParent(); at; at = at->getParent())
      if (builder.getPass().frames.find(*at))
        ++depth;
    resources::Object *connector =
        graph.make("NSNibConnector", "NSNibConnector");
    connector->setObject("NSSource", builder.getObject(*node));
    connector->setObject(
        "NSLabel",
        graph.text("NSString",
                   "Encoding NSStackView requires being decoded before other "
                   "connections with an early decoding order priority of " +
                       std::to_string(1000000 - 10 * depth) + "."));
    connectors.push_back(connector);
  }
  return connectors;
}

} // namespace appkit
