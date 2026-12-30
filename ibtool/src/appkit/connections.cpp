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

#include <algorithm>
#include <string>
#include <tuple>

namespace appkit {

namespace {

struct Connection {
  bool action;
  // Ids that are numbers come first, by their value; the others by bytes.
  bool named;
  int64_t number;
  std::string source;
  std::string label; // of outlets
  resources::Object *connector;

  bool operator<(const Connection &other) const {
    return std::tie(action, named, number, source, label) <
           std::tie(other.action, other.named, other.number, other.source,
                    other.label);
  }
};

void setSource(Connection &connection, const std::string &id) {
  const size_t start = !id.empty() && id[0] == '-' ? 1 : 0;
  connection.named =
      id.size() == start || id.size() - start > 18 ||
      id.find_first_not_of("0123456789", start) != std::string::npos;
  if (connection.named)
    connection.source = id;
  else
    connection.number = std::stoll(id);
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
  if (source.getName() != "menuItem") {
    reader.refuseElement("is only supported for menu items");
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

void readConnections(const document::Node &source,
                     const document::Node *firstResponder,
                     std::vector<Connection> &connections,
                     nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  const document::Node *list =
      document::Reader(source, problems).child("connections", "");
  if (!list)
    return;

  document::Reader reader(*list, problems);
  for (const document::Node *child : list->getChildren()) {
    const bool action = child->getName() == "action";
    if (!action && child->getName() != "outlet")
      continue;
    document::Reader entry(*child, problems);
    Connection connection{action, false, 0, "", "", nullptr};
    setSource(connection, source.getID());
    connection.connector =
        action ? makeAction(entry, source, firstResponder, builder)
               : makeOutlet(entry, source, connection.label, builder);
    if (connection.connector)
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

} // namespace appkit
