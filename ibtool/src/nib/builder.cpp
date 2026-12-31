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

#include "nib/builder.h"

#include <algorithm>
#include <cstring>

namespace nib {

resources::Object *makePlain(document::Reader &reader, const Element &element,
                             Builder &builder) {
  if (reader.has("customClass")) {
    reader.text("customClass", "");
    reader.refuseElement("cannot have a custom class");
  }
  return builder.getGraph().make(element.className, element.className);
}

const Element *findElement(const Element *elements, size_t count,
                           const std::string &name) {
  for (size_t i = 0; i < count; ++i)
    if (name == elements[i].name)
      return &elements[i];
  return nullptr;
}

Builder::Builder(const Pass &pass, const Part &part, bool prototype)
    : pass(pass), part(part), prototype(prototype), graph(pass.rules) {}

bool Builder::contains(const document::Node &node) const {
  const auto has = [](const std::vector<const document::Node *> &nodes,
                      const document::Node *node) {
    return std::find(nodes.begin(), nodes.end(), node) != nodes.end();
  };
  // The nearest of the two decides: an excluded subtree can have a root of
  // its own NIB.
  for (const document::Node *at = &node; at; at = at->getParent()) {
    if (has(part.roots, at))
      return true;
    if (has(part.excluded, at))
      return false;
  }
  return false;
}

bool hasSubviewList(const Element &element, const std::string &name) {
  const char *at = element.subviewLists;
  while (at && *at) {
    const size_t length = std::strcspn(at, " ");
    if (name.size() == length && name.compare(0, length, at, length) == 0)
      return true;
    at += length + (at[length] ? 1 : 0);
  }
  return false;
}

bool Builder::fits(const document::Node &node, const Element &element) const {
  if (element.roles & Anywhere)
    return true;
  const document::Node *parent = node.getParent();
  if (!parent)
    return false;
  if (parent->getName() == "objects")
    return (element.roles & AsObject) != 0;
  std::string place = parent->getName() + "/" + node.getKey();
  // A list has its place in the element around it.
  const document::Node *owner = parent->getParent();
  if (owner) {
    const Element *around = findElement(pass.elements, pass.elementCount,
                                        owner->getName());
    if (around && hasSubviewList(*around, parent->getName())) {
      if (element.roles & AsSubview)
        return true;
      place = owner->getName() + "/subviews";
    } else if (parent->getName() == "subviews") {
      return false;
    } else if (parent->getName() == "items" ||
               parent->getName() == "tableColumns" ||
               parent->getName() == "tabViewItems" ||
               parent->getName() == "prototypeCellViews") {
      // Lists of parts, which only one kind of element has.
      place = owner->getName() + "/" + parent->getName();
    }
  }
  const char *at = element.parts;
  while (at && *at) {
    const size_t length = std::strcspn(at, " ");
    if (place.compare(0, place.size(), at, length) == 0)
      return true;
    at += length + (at[length] ? 1 : 0);
  }
  return false;
}

Builder::Entry *Builder::getEntry(const document::Node &node) {
  const auto at = entries.find(node.getIndex());
  if (at != entries.end())
    return &at->second;
  if (!contains(node))
    return nullptr;

  const Element *element =
      findElement(pass.elements, pass.elementCount, node.getName());
  if (!element)
    return nullptr;

  Entry &entry = entries[node.getIndex()];
  entry = Entry{&node, element, nullptr, false};
  document::Reader reader(node, pass.problems);
  if (!(element->roles & MayLackID) && !reader.requireID())
    return &entry;
  if (!fits(node, *element)) {
    reader.refuseElement("is not supported here");
    return &entry;
  }
  entry.object = element->create(reader, *element, *this);
  return &entry;
}

resources::Object *Builder::getObject(const document::Node &node) {
  const Entry *entry = getEntry(node);
  return entry ? entry->object : nullptr;
}

resources::Object *Builder::findObject(const document::Node &node) const {
  const auto at = entries.find(node.getIndex());
  return at == entries.end() ? nullptr : at->second.object;
}

resources::Object *Builder::getParent(const document::Node &node) const {
  const auto at = parents.find(node.getIndex());
  return at == parents.end() ? nullptr : at->second;
}

resources::Object *Builder::getSuperview(const document::Node &node) const {
  const auto at = superviews.find(node.getIndex());
  return at == superviews.end() ? nullptr : at->second;
}

const Rect *Builder::findFrame(const document::Node &view) const {
  const auto at = placed.find(view.getIndex());
  return at == placed.end() ? pass.frames.find(view) : &at->second;
}

const Note *Builder::findNote(const document::Node &node) const {
  const auto at = notes.find(node.getIndex());
  return at == notes.end() ? nullptr : at->second.get();
}

resources::Object *Builder::compile(const document::Node &node) {
  Entry *entry = getEntry(node);
  if (!entry && contains(node))
    pass.problems.add(node,
                      document::describe(node) + " is not supported.");
  if (!entry || !entry->object)
    return nullptr;
  if (!entry->filled) {
    entry->filled = true;
    document::Reader reader(node, pass.problems);
    // Whether the editor lets the translation change the object; both give
    // the same output.
    const document::Choice access[] = {
        {"none", 0}, {"localizable", 1}, {nullptr, 0}};
    if (entry->element->roles & HasAccessControl)
      reader.choice("propertyAccessControl", access, 0);
    if (entry->element->fill) {
      entry->element->fill(reader, *entry->object, *this);
    }
  }
  return entry->object;
}

std::vector<const document::Node *> Builder::getNodes() const {
  std::vector<const document::Node *> nodes;
  for (const auto &entry : entries)
    if (entry.second.object)
      nodes.push_back(entry.second.node);
  return nodes;
}

// An element of the table that was looked at and left out would be missing
// in the archive without a word.
void Builder::findLeftOut(const document::Node &node) const {
  if (std::find(part.excluded.begin(), part.excluded.end(), &node) !=
      part.excluded.end())
    return;
  const Element *element =
      findElement(pass.elements, pass.elementCount, node.getName());
  if (element && !(element->roles & Anywhere) &&
      entries.find(node.getIndex()) == entries.end())
    pass.problems.add(node,
                      document::describe(node) + " is not supported here.");
  for (const document::Node *child : node.getChildren())
    findLeftOut(*child);
}

bool Builder::finish(const resources::Object &root, util::Bytes &data) {
  for (const auto &entry : entries)
    if (entry.second.object && !entry.second.filled)
      pass.problems.add(*entry.second.node,
                        document::describe(*entry.second.node) +
                            " is used where it cannot be compiled.");
  for (const document::Node *node : part.roots)
    findLeftOut(*node);
  if (!pass.problems.empty())
    return false;

  std::string error;
  if (!resources::encodeNib(graph, root, pass.variant, data, error)) {
    pass.problems.add("Internal error: " + error + ".");
    return false;
  }
  return true;
}

} // namespace nib
