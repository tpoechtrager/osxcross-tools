/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "uikit/cell-archives.h"

#include <algorithm>
#include <memory>

#include "uikit/archives.h"
#include "uikit/view-places.h"

namespace uikit {

int getPrototypeRank(const document::Node &node) {
  if (node.getKey() == "sectionHeaderView")
    return 1;
  return node.getKey() == "sectionFooterView" ? 2 : 0;
}

bool isCell(const document::Node &node) {
  return node.getName() == "tableViewCell" ||
         node.getName() == "collectionViewCell";
}

void findCells(Archive &view, document::Problems &problems) {
  std::vector<std::pair<int64_t, const document::Node *>> hosts;
  for (const auto &place : placeViews(*view.principal, true, false))
    if (place.first->getName() == "tableView" ||
        place.first->getName() == "collectionView")
      hosts.emplace_back(place.second, place.first);
  std::sort(hosts.begin(), hosts.end());
  for (const auto &host : hosts) {
    for (const Prototype &prototype :
         readPrototypes(*host.second, problems)) {
      std::shared_ptr<Archive> cell = std::make_shared<Archive>();
      cell->kind = Archive::CELL;
      cell->controller = view.controller;
      cell->controllerNode = view.controllerNode;
      cell->principal = prototype.node;
      cell->prototype = prototype;
      cell->host = host.second;
      cell->part.roots.push_back(prototype.node);
      cell->topLevel = view.topLevel;
      cell->topLevel.resize(2); // the owner and the First Responder
      cell->topLevel.push_back({TopObject::OBJECT, prototype.node});
      view.part.excluded.push_back(prototype.node);
      view.cells.push_back(std::move(cell));
    }
  }
}

CellConnections::CellConnections(
    std::vector<Archive> &archives,
    const std::set<const document::Node *> &responders, const Members &members,
    document::Problems &problems)
    : responders(responders), members(members), archives(archives),
      problems(problems) {
  for (Archive &view : archives)
    for (const auto &cell : view.cells)
      cells[cell->principal] = Cell{&view, cell.get()};
}

const CellConnections::Cell *
CellConnections::find(const document::Node *node) const {
  for (; node; node = node->getParent()) {
    const auto found = cells.find(node);
    if (found != cells.end())
      return &found->second;
  }
  return nullptr;
}

void CellConnections::addOutside(Archive &archive,
                                 const document::Node *node) {
  const auto inserted = listed.emplace(
      &archive, std::set<const document::Node *>());
  std::set<const document::Node *> &known = inserted.first->second;
  if (inserted.second)
    known.insert(archive.outside.begin(), archive.outside.end());
  if (known.insert(node).second)
    archive.outside.push_back(node);
}

bool CellConnections::assign(const Connection &connection) {
  const bool segue = connection.kind == Connection::SEGUE ||
                     connection.kind == Connection::TEMPLATE;
  const document::Node *target = segue ? nullptr : connection.destination;
  const Cell *from = find(connection.source);
  const Cell *to = target ? find(target) : nullptr;
  if (!from && !to)
    return false;
  const bool responder = target && responders.count(target);
  // Apple's ibtool drops an outlet of a prototype to the First Responder.
  // Collections and containers of prototypes were not measured.
  if (!from || (to && to->cell != from->cell) ||
      connection.kind == Connection::EMBED ||
      (responder && connection.kind != Connection::ACTION) ||
      (connection.kind == Connection::COLLECTION && !to)) {
    problems.add(*connection.node,
                 document::describe(*connection.node) +
                     " of or to a prototype is not supported.");
    return true;
  }
  Archive &cell = *from->cell, &view = *from->view;
  cell.connections.push_back(connection);
  if (target && !to && !responder) {
    addOutside(cell, target);
    const std::vector<size_t> found = members.find(target);
    if (!std::binary_search(found.begin(), found.end(),
                            size_t(&view - archives.data())))
      named.emplace_back(&view, target);
  }
  // The controller has the template of a segue.
  if (segue) {
    addOutside(cell, connection.node);
    named.emplace_back(&view, connection.node);
  }
  return true;
}

void CellConnections::finish() {
  for (const auto &entry : named)
    addOutside(*entry.first, entry.second);
}

std::string getPrototypesName(const document::Node &view) {
  return "prototypes " + view.getID();
}

void announceCellNibs(const Archive &view, nib::Builder &builder) {
  for (const auto &cell : view.cells)
    builder.getNamed(getPrototypesName(*cell->host)) =
        builder.getGraph().list("NSArray");
}

bool addCellNibs(const Archive &view, const Surroundings &surroundings,
                 nib::Builder &builder) {
  const nib::Pass &pass = builder.getPass();
  resources::Graph &graph = builder.getGraph();
  std::map<const document::Node *, std::vector<PrototypeNib>> hosts;
  for (const auto &cell : view.cells) {
    PrototypeNib nib;
    nib.prototype = cell->prototype;
    std::vector<const document::Node *> outside;
    if (!makeCellNib(pass, *cell, outside, nib.data))
      return false;
    for (const document::Node *node : outside) {
      const auto proxy = surroundings.proxies.find(node);
      resources::Object *object = proxy != surroundings.proxies.end()
                                      ? proxy->second.object
                                      : builder.findObject(*node);
      if (!object) {
        pass.problems.add(*node, "A connection of a prototype to " +
                                     document::describe(*node) +
                                     " is not supported.");
        return false;
      }
      nib.external.emplace_back(getUpstreamName(nib.external.size() + 1),
                                object);
    }
    std::sort(nib.external.begin(), nib.external.end());
    hosts[cell->host].push_back(std::move(nib));
  }
  for (auto &host : hosts) {
    if (resources::Object *object = builder.findObject(*host.first))
      setPrototypeNibs(*object, host.first->getName() == "tableView",
                       host.second, graph);
  }
  return true;
}

} // namespace uikit
