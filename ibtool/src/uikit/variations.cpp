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

#include "uikit/variations.h"

#include <algorithm>
#include <set>
#include <string>

namespace uikit {

namespace {

const document::Choice Sizes[] = {
    {"compact", 1}, {"regular", 2}, {nullptr, 0}};

// "default", or names with values in this order, joined by "-". Only the
// idiom of the Mac was measured.
bool parseKey(const std::string &key, Traits &traits) {
  if (key == "default")
    return true;
  const struct {
    const char *name;
    int Traits::*trait;
    bool sizes;
  } names[] = {{"heightClass=", &Traits::vertical, true},
               {"userInterfaceIdiom=", &Traits::idiom, false},
               {"widthClass=", &Traits::horizontal, true}};
  size_t at = 0, next = 0;
  while (at < key.size()) {
    const size_t end = std::min(key.find('-', at), key.size());
    const std::string part = key.substr(at, end - at);
    bool found = false;
    for (; next < 3 && !found; ++next) {
      const std::string name = names[next].name;
      if (part.compare(0, name.size(), name) != 0)
        continue;
      const std::string value = part.substr(name.size());
      int number = 0;
      if (names[next].sizes) {
        for (const document::Choice *size = Sizes; size->name; ++size)
          if (value == size->name)
            number = static_cast<int>(size->value);
      } else if (value == "mac") {
        number = 5;
      }
      if (!number)
        return false;
      traits.*names[next].trait = number;
      found = true;
    }
    if (!found || end + 1 == key.size())
      return false;
    at = end + 1;
  }
  return !traits.isDefault();
}

} // unnamed namespace

std::vector<const document::Node *> findChildren(const document::Node &node,
                                                 const char *name) {
  std::vector<const document::Node *> found;
  for (const document::Node *child : node.getChildren())
    if (child->getName() == name)
      found.push_back(child);
  return found;
}

// The <mask> of this key in a variation, or null.
const document::Node *findMask(const document::Node &variation,
                               const char *key) {
  return document::findChild(variation, "mask", key);
}

// The elements that a mask of 'node' can name: its constraints or subviews.
std::vector<const document::Node *> getCandidates(const document::Node &node,
                                                  const char *list) {
  std::vector<const document::Node *> candidates;
  for (const document::Node *child : node.getChildren())
    if (child->getName() == list)
      for (const document::Node *item : child->getChildren())
        candidates.push_back(item);
  return candidates;
}

Mask readMask(const document::Node &mask,
              const std::vector<const document::Node *> &candidates,
              document::Problems &problems) {
  Mask result;
  document::Reader reader(mask, problems);
  reader.text("key", "");
  const std::set<const document::Node *> known(candidates.begin(),
                                               candidates.end());
  std::set<const document::Node *> seen;
  for (const document::Node *child : mask.getChildren()) {
    const bool include = child->getName() == "include";
    if (!include && child->getName() != "exclude")
      continue;
    document::Reader entry(*child, problems);
    // Apple's ibtool takes such an entry and writes nothing for it.
    if (!entry.has("reference"))
      entry.refuseElement("without a reference is not supported");
    const document::Node *target = entry.reference("reference");
    if (!target)
      continue;
    if (!known.count(target))
      entry.refuse("reference");
    else if (!seen.insert(target).second)
      entry.refuseElement("names an object of the mask a second time");
    else
      (include ? result.included : result.excluded).push_back(target);
  }
  return result;
}

std::vector<Variation> readVariations(const document::Node &node,
                                      document::Problems &problems) {
  std::vector<Variation> variations;
  std::set<std::tuple<int, int, int>> seen;
  for (const document::Node *child : findChildren(node, "variation")) {
    document::Reader reader(*child, problems);
    Variation variation{child, Traits()};
    const std::string key = reader.text("key", "");
    if (!parseKey(key, variation.traits))
      reader.refuse("key");
    else if (!seen
                  .insert(std::make_tuple(variation.traits.idiom,
                                          variation.traits.horizontal,
                                          variation.traits.vertical))
                  .second)
      reader.refuseElement("repeats the key of another one");
    else
      variations.push_back(variation);
  }
  return variations;
}

} // namespace uikit
