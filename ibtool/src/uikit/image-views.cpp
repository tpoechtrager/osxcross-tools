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
#include "uikit/views.h"

namespace uikit {

resources::Object *makeImage(document::Reader &reader, const char *attribute,
                             nib::Builder &builder) {
  const std::string name = reader.text(attribute, "");
  if (name.empty()) {
    reader.refuse(attribute);
    return nullptr;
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
  return image;
}

void fillImageView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  if (!setViewValues(reader, object, builder, Usual()))
    return;

  if (reader.has("image"))
    if (resources::Object *image = makeImage(reader, "image", builder))
      object.setObject("UIImage", image);

  setOwnConstraints(node, object, builder);
}

} // namespace uikit
