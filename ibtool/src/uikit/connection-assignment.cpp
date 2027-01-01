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

#include "uikit/connection-assignment.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>

#include "document/reader.h"
#include "uikit/cell-archives.h"
#include "uikit/members.h"

namespace uikit {

void collectNodes(const document::Node &node,
                  std::vector<const document::Node *> &nodes) {
  nodes.push_back(&node);
  const document::Node *first =
      isCell(node) ? document::findChild(node, "connections", "") : nullptr;
  if (first)
    collectNodes(*first, nodes);
  std::vector<const document::Node *> children = node.getChildren();
  if (node.getName() == "collectionView")
    std::stable_sort(children.begin(), children.end(),
                     [](const document::Node *a, const document::Node *b) {
                       return getPrototypeRank(*a) < getPrototypeRank(*b);
                     });
  for (const document::Node *child : children)
    if (child != first)
      collectNodes(*child, nodes);
}

// A connection that an object of a view has, or that leads to one, is in the
// NIB of the view; any other one is in the NIB of the controller that has both
// ends. Each NIB has its own proxy for the First Responder, and one for each
// other object that it does not have.
void assignConnections(const std::vector<Connection> &connections,
                       document::Problems &problems, Storyboard &storyboard) {
  std::set<const document::Node *> responders, reached;
  // The scene of each controller, object beside one and their elements.
  std::map<const document::Node *, size_t> sceneOf;
  for (size_t i = 0; i < storyboard.scenes.size(); ++i) {
    const Scene &scene = storyboard.scenes[i];
    responders.insert(scene.firstResponder);
    std::vector<const document::Node *> nodes;
    if (scene.controller != NoController)
      collectNodes(*storyboard.controllers[scene.controller].node, nodes);
    for (const document::Node *other : scene.others)
      collectNodes(*other, nodes);
    if (scene.firstResponder)
      nodes.push_back(scene.firstResponder);
    for (const document::Node *node : nodes)
      sceneOf.emplace(node, i);
    if (scene.controller != NoController &&
        storyboard.controllers[scene.controller].reachable)
      reached.insert(nodes.begin(), nodes.end());
  }

  const Members members(storyboard.archives);
  CellConnections cells(storyboard.archives, responders, members, problems);
  std::vector<std::set<const document::Node *>> named(
      storyboard.archives.size());
  for (const Connection &connection : connections) {
    if (!reached.count(connection.source))
      continue;
    const bool segue = connection.kind == Connection::SEGUE ||
                       connection.kind == Connection::TEMPLATE;
    const document::Node *target = segue ? nullptr : connection.destination;
    // Interface Builder cannot connect the objects of two scenes. Apple's
    // ibtool leaves such a connection out of every NIB.
    if (target && connection.kind != Connection::EMBED) {
      const auto scene = sceneOf.find(target);
      if (scene != sceneOf.end() &&
          scene->second != sceneOf.at(connection.source)) {
        problems.add(*connection.node,
                     document::describe(*connection.node) +
                         " connects objects of two scenes, which is not "
                         "supported.");
        continue;
      }
    }
    if (cells.assign(connection))
      continue;
    const std::vector<size_t> sources = members.find(connection.source);
    const std::vector<size_t> targets =
        target ? members.find(target) : std::vector<size_t>();
    std::vector<size_t> either;
    std::set_union(sources.begin(), sources.end(), targets.begin(),
                   targets.end(), std::back_inserter(either));
    const bool view =
        std::any_of(either.begin(), either.end(), [&](size_t archive) {
          return storyboard.archives[archive].kind == Archive::VIEW;
        });
    const bool responder = target && responders.count(target);
    bool assigned = false;
    for (size_t index : either) {
      Archive &archive = storyboard.archives[index];
      const bool source =
          std::binary_search(sources.begin(), sources.end(), index);
      const bool destination =
          std::binary_search(targets.begin(), targets.end(), index);
      if (view ? archive.kind != Archive::VIEW
               : archive.kind != Archive::CONTROLLER || !source ||
                     (target && !destination && !responder))
        continue;
      assigned = true;
      archive.connections.push_back(connection);
      // The template of a segue belongs to the controller.
      const document::Node *segueTemplate =
          view && (segue || connection.kind == Connection::EMBED)
              ? connection.node
              : nullptr;
      for (const document::Node *end :
           {source ? nullptr : connection.source,
            !target || destination || responder ? nullptr : target,
            segueTemplate})
        if (end && named[index].insert(end).second)
          archive.outside.push_back(end);
    }
    // A segue of a controller that has no NIB of its own or of a parent.
    if (!assigned)
      problems.add(*connection.node,
                   document::describe(*connection.node) +
                       " connects objects that no NIB has together, which is "
                       "not supported.");
  }
  cells.finish();
}

} // namespace uikit
