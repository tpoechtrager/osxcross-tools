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

#include "uikit/storyboard.h"

#include <string>

namespace uikit {

namespace {

std::string getAttribute(const document::Node &node, const char *name) {
  const std::string *value = document::findValue(node, name);
  return value ? *value : std::string();
}

} // unnamed namespace

const Archive *Storyboard::findArchive(Archive::Kind kind,
                                       size_t controller) const {
  const size_t index = controllers[controller].archives[kind];
  return index == NoArchive ? nullptr : &archives[index];
}

plist::Value Storyboard::makeInfo() const {
  plist::Value nibs = plist::makeDict();
  plist::Value references = plist::makeDict();
  for (const Controller &controller : controllers) {
    if (controller.ownNib)
      nibs.set(controller.name, plist::makeString(controller.name));
    if (!controller.external)
      continue;
    plist::Value reference = plist::makeDict();
    reference.set(
        "UIReferencedStoryboardName",
        plist::makeString(getAttribute(*controller.node, "storyboardName")));
    // Also an empty one is written.
    if (const std::string *identifier =
            document::findValue(*controller.node, "referencedIdentifier"))
      reference.set("UIReferencedControllerIdentifier",
                    plist::makeString(*identifier));
    references.set(controller.name, reference);
  }
  plist::Value info = plist::makeDict();
  if (initial != NoController)
    info.set("UIStoryboardDesignatedEntryPointIdentifier",
             plist::makeString(controllers[initial].name));
  info.set("UIViewControllerIdentifiersToNibNames", nibs);
  if (references.size())
    info.set("UIViewControllerIdentifiersToExternalStoryboardReferences",
             references);
  info.set("UIStoryboardVersion", plist::makeInteger(1));
  return info;
}

} // namespace uikit
