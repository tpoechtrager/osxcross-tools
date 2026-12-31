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

#include "uikit/proxies.h"

#include <string>

namespace uikit {

resources::Object *makeProxy(resources::Graph &graph,
                             const std::string &name) {
  resources::Object *proxy = graph.make("UIProxyObject", "UIProxyObject");
  proxy->setObject("UIProxiedObjectIdentifier",
                   graph.text("NSString", name));
  return proxy;
}

resources::Object *makeProxyObject(document::Reader &reader,
                                   const nib::Element &,
                                   nib::Builder &builder) {
  const std::string name = reader.text("placeholderIdentifier", "");
  if (name != "IBFilesOwner" && name != "IBFirstResponder") {
    reader.refuse("placeholderIdentifier");
    return nullptr;
  }
  return makeProxy(builder.getGraph(), name);
}

void fillProxyObject(document::Reader &reader, resources::Object &,
                     nib::Builder &) {
  // The class of what stands there is not part of a NIB.
  for (const char *attribute :
       {"customClass", "customModule", "customModuleProvider"})
    reader.text(attribute, "");
}

} // namespace uikit
