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

#include "uikit/size-classes.h"

#include <set>
#include <string>

#include "uikit/variations.h"
#include "uikit/walk.h"

namespace uikit {

bool isUninstalled(const document::Node &node, const nib::Builder &builder) {
  const nib::Note *note = builder.findNote(node);
  return note && static_cast<const Note *>(note)->uninstalled;
}

namespace {

// The variations and masks of one element, into its note.
void readElement(const document::Node &node, bool storyboard,
                 nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  if (findChildren(node, "variation").empty())
    return;
  const std::vector<Variation> variations = readVariations(node, problems);
  // Apple's ibtool applies those for the traits of the simulated device of a
  // storyboard to the views themselves, which is not supported.
  if (storyboard) {
    for (const Variation &variation : variations)
      document::Reader(*variation.node, problems)
          .refuseElement("in a storyboard is not supported");
    return;
  }
  Note &note = getNote(node, builder);
  note.variations = variations;
  for (const bool views : {true, false}) {
    const char *key = views ? "subviews" : "constraints";
    const std::vector<const document::Node *> candidates =
        getCandidates(node, key);
    for (const Variation &variation : variations)
      if (const document::Node *mask = findMask(*variation.node, key)) {
        const Mask read = readMask(*mask, candidates, problems);
        // A mask that names nothing gives no record.
        if (!mask->getChildren().empty())
          (views ? note.subviewMasks : note.constraintMasks)
              .emplace_back(variation.traits, read);
      }
  }
  for (const auto *masks : {&note.subviewMasks, &note.constraintMasks})
    for (const auto &mask : *masks)
      if (mask.first.isDefault())
        for (const document::Node *target : mask.second.excluded)
          getNote(*target, builder).uninstalled = true;
}

} // unnamed namespace

void readSizeClasses(const document::Node &node, bool storyboard,
                     nib::Builder &builder) {
  const document::Document &document = builder.getPass().document;
  document::Problems &problems = builder.getPass().problems;
  readElement(node, storyboard, builder);
  // A view that is not installed by the mask of its superview is noted now.
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "subviews")
      for (const document::Node *view : child->getChildren())
        readSizeClasses(*view, storyboard, builder);
    else if (child->getKey() == "contentView")
      readSizeClasses(*child, storyboard, builder);
  for (const document::Node *list : findChildren(node, "constraints"))
    for (const document::Node *constraint : list->getChildren()) {
      readElement(*constraint, storyboard, builder);
      // A placeholder has no constants to switch.
      if (document::findValue(*constraint, "placeholder"))
        for (const document::Node *variation :
             findChildren(*constraint, "variation"))
          document::Reader(*variation, problems).number("constant", 0);
      // A constraint about a view that is not installed is not installed
      // either.
      for (const char *item : {"firstItem", "secondItem"})
        if (const std::string *id = document::findValue(*constraint, item))
          if (const document::Node *target = document.find(*id))
            if (isUninstalled(*target, builder))
              getNote(*constraint, builder).uninstalled = true;
    }
}

std::vector<resources::Object *>
getInstalled(const std::vector<resources::Object *> &objects,
             const document::Node &owner, const char *list,
             const nib::Builder &builder) {
  std::set<const resources::Object *> excluded;
  for (const document::Node *items : findChildren(owner, list))
    for (const document::Node *item : items->getChildren())
      if (isUninstalled(*item, builder))
        excluded.insert(builder.findObject(*item));
  std::vector<resources::Object *> installed;
  for (resources::Object *object : objects)
    if (!excluded.count(object))
      installed.push_back(object);
  return installed;
}

} // namespace uikit
