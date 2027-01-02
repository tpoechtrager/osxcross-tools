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

#include "uikit/connection-numbers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "uikit/static-cells.h"
#include "uikit/view-places.h"

namespace uikit {

namespace {

// The collections that name objects outside of the NIB, in the order in which
// Apple's ibtool numbers these. False where that order was not measured or
// changes from run to run.
//
// The collections of views need one label. Their views count in the order of
// placeViews() for a prototype, whatever the list has. Beside them the
// controller may be the source of collections, and these may name no other
// object outside; other objects outside were not measured as sources. It
// comes first if the label of its first collection in the document is below
// that of the views, and last if all its labels are above. Its number changes
// from run to run if only some of them are below.
bool sortCollections(const Connections &connections,
                     const document::Node &view,
                     const document::Node *controller,
                     std::vector<const Collection *> &sorted) {
  if (hasStaticCells(view))
    return false;
  const auto places = placeViews(view, false, true);
  std::vector<std::pair<int64_t, const Collection *>> ofViews;
  std::vector<const Collection *> ofOutside;
  for (const Collection &collection : connections.collections) {
    if (collection.outside.empty())
      continue;
    if (collection.source == controller) {
      if (collection.outside.size() > 1 ||
          collection.outside.front() != controller)
        return false;
      ofOutside.push_back(&collection);
      continue;
    }
    const auto place = places.find(collection.source);
    if (place == places.end() ||
        (!ofViews.empty() &&
         ofViews.front().second->label != collection.label))
      return false;
    ofViews.emplace_back(place->second, &collection);
  }
  if (ofViews.empty())
    return false;
  std::sort(ofViews.begin(), ofViews.end());
  for (const auto &entry : ofViews)
    sorted.push_back(entry.second);
  if (ofOutside.empty())
    return true;

  // Measured with labels that differ in their first letter, in lower case.
  const char initial = ofViews.front().second->label[0];
  size_t below = 0;
  for (const Collection *collection : ofOutside) {
    const char own = collection->label[0];
    if (own == initial || own < 'a' || own > 'z' || initial < 'a' ||
        initial > 'z')
      return false;
    below += own < initial;
  }
  const bool first = ofOutside.front()->label[0] < initial;
  if (!first && below)
    return false;
  sorted.insert(first ? sorted.begin() : sorted.end(), ofOutside.front());
  return true;
}

} // unnamed namespace

std::vector<const document::Node *>
orderOutside(const Connections &connections, const document::Node &view,
             const document::Node *controller, document::Problems &problems) {
  std::vector<const document::Node *> order;
  std::set<const document::Node *> numbered;
  // Segue templates get the numbers after all other objects.
  const auto number = [&](const document::Node *node) {
    if (node && node->getName() != "segue" && numbered.insert(node).second)
      order.push_back(node);
  };

  std::set<const document::Node *> collected;
  std::vector<const Collection *> collections;
  for (const Collection &collection : connections.collections) {
    if (!collection.outside.empty())
      collections.push_back(&collection);
    collected.insert(collection.outside.begin(), collection.outside.end());
  }
  // One collection or one object needs no order of the collections.
  if (collections.size() > 1 && collected.size() > 1) {
    collections.clear();
    if (!sortCollections(connections, view, controller, collections))
      problems.add(view, "Several outlet collections that name different "
                         "objects outside of the view are not supported in "
                         "this arrangement.");
  }
  for (const Collection *collection : collections)
    for (const document::Node *node : collection->outside)
      number(node);

  // Of connections that only their places tell apart, Apple's ibtool does not
  // always number in the order of the list. It does in a view with static
  // cells where all of them name tap recognizers, which was measured, but not
  // where the controller is among them.
  for (const std::vector<ConnectionEntry> *kind :
       {&connections.outlets, &connections.actions})
    for (size_t first = 0, end = 0; first < kind->size(); first = end) {
      std::set<const document::Node *> added;
      bool recognizers = hasStaticCells(view);
      for (end = first;
           end < kind->size() && (*kind)[end].equalsUpToPlaces((*kind)[first]);
           ++end) {
        const document::Node *node = (*kind)[end].outside;
        if (!node || node->getName() == "segue")
          continue;
        recognizers &= node->getName() == "tapGestureRecognizer";
        if (!numbered.count(node))
          added.insert(node);
      }
      if (added.size() > 1 && !recognizers)
        problems.add(view, "Connections \"" + (*kind)[first].label +
                               "\" that differ only in the object outside of "
                               "the view are not supported.");
      for (size_t i = first; i < end; ++i)
        number((*kind)[i].outside);
    }
  return order;
}

} // namespace uikit
