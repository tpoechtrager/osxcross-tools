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

#include "uikit/controllers.h"

namespace uikit {

std::string getViewNibName(const document::Node &controller,
                           const document::Node &view) {
  return controller.getID() + "-view-" + view.getID();
}

nib::Part makeControllerPart(const document::Node &controller,
                             const document::Node &view) {
  nib::Part part;
  part.roots.push_back(&controller);
  part.excluded.push_back(&view);
  return part;
}

resources::Object *makeController(document::Reader & /*reader*/,
                                  const nib::Element &element,
                                  nib::Builder &builder) {
  return builder.getGraph().make("UIClassSwapper", element.className);
}

void fillController(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node *view = reader.child("view", "view");
  object.setObject("UIExternalObjectsTableForViewLoading",
                   graph.dictionary("NSDictionary"));
  if (view)
    object.setObject(
        "UINibName",
        graph.text("NSString", getViewNibName(reader.getNode(), *view)));
  resources::Object *className =
      graph.text("NSString", "UIViewController");
  object.setObject("UIClassName", className);
  object.setObject("UIOriginalClassName", className);
}

} // namespace uikit
