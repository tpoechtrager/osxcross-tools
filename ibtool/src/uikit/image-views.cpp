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

#include "uikit/image-views.h"

#include <string>

#include "document/resources.h"
#include "uikit/constraints.h"
#include "uikit/views.h"
#include "uikit/walk.h"

namespace uikit {

namespace {

// The image is a placeholder that UIKit replaces by that of the app.
void setImage(document::Reader &reader, resources::Object &view,
              nib::Builder &builder) {
  const std::string name = reader.text("image", "");
  if (name.empty()) {
    reader.refuse("image");
    return;
  }
  // Apple's output is the same without the resource, and its size changes
  // nothing.
  document::findResource(builder.getPass().document, "image", name,
                         builder.getPass().problems);
  resources::Graph &graph = builder.getGraph();
  resources::Object *image =
      graph.make("UIImageNibPlaceholder", "UIImageNibPlaceholder");
  image->setNumber("UIImageWidth", 1);
  image->setNumber("UIImageHeight", 1);
  image->setObject("UIResourceName", graph.text("NSString", name));
  image->setObject("UISystemSymbolResourceName", nullptr);
  image->setObject("UISymbolImageConfiguration", nullptr);
  image->setObject("UIResourceCatalogName", nullptr);
  view.setObject("UIImage", image);
}

} // unnamed namespace

void fillImageView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  if (!setViewValues(reader, object, builder, Usual()))
    return;

  if (reader.has("image"))
    setImage(reader, object, builder);

  std::vector<const document::Node *> named;
  const std::vector<resources::Object *> constraints =
      makeConstraints(node, builder, named);
  if (!constraints.empty())
    object.setObject("UIViewAutolayoutConstraints",
                     makeList(builder, constraints));
  Note &note = getNote(node, builder);
  note.references.insert(note.references.end(), constraints.begin(),
                         constraints.end());
}

} // namespace uikit
