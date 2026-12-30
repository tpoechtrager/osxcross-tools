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

#include "document/design-names.h"

namespace document {

namespace {

struct DesignAttribute {
  const char *element; // "*": of any element
  const char *attribute;
};

// "sweep" is report/2026-12-27/ibtool-gen/sweep.md, "options" a pair of
// documents in the reference of 2026-12-30.
const DesignAttribute DesignAttributes[] = {
    {"*", "userLabel"},                // sweep: no change
    {"document", "toolsVersion"},      // sweep: no change
    {"document", "systemVersion"},     // sweep: no change
    {"plugIn", "version"},             // sweep: no change
    {"scene", "sceneID"},              // sweep: no change
    {"application", "sceneMemberID"},  // no id of a scene in any archive
};

} // unnamed namespace

bool isDesignAttribute(const std::string &element,
                       const std::string &attribute) {
  for (const DesignAttribute &design : DesignAttributes)
    if (attribute == design.attribute &&
        (element == design.element || std::string("*") == design.element))
      return true;
  return false;
}

bool isDesignElement(const Node &node) {
  // The place of an object on the canvas of the editor (sweep: no change).
  return node.getName() == "point" && node.getKey() == "canvasLocation" &&
         node.getChildren().empty();
}

} // namespace document
