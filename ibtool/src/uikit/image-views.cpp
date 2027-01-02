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
#include "uikit/symbol-images.h"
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
  document::Problems &problems = builder.getPass().problems;
  if (const document::Node *resource = document::findResource(
          builder.getPass().document, "image", name, problems)) {
    // A symbol of that name leaves an image without a catalog as it is.
    document::Reader entry(*resource, problems);
    if (entry.has("catalog") && entry.text("catalog", "") != "system")
      entry.refuse("catalog");
  }
  // Everything in the NIB with this name shares one object.
  resources::Object *&image = builder.getNamed("image " + name);
  if (image)
    return image;
  resources::Graph &graph = builder.getGraph();
  image = graph.make("UIImageNibPlaceholder", "UIImageNibPlaceholder");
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
  // A view that prefers a symbol configuration is not opaque for Apple's
  // ibtool, whatever the document says. An empty element is none.
  Usual usual;
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "preferredSymbolConfiguration" &&
        (document::findValue(*child, "scale") ||
         document::findValue(*child, "configurationType")))
      usual.opaque = false;
  if (!setViewValues(reader, object, builder, usual))
    return;

  const StateImage image = makeStateImage(reader, builder);
  if (image.image)
    object.setObject("UIImage", image.image);
  if (image.configuration)
    object.setObject("UIPreferredSymbolConfiguration", image.configuration);

  if (reader.flag("adjustsImageSizeForAccessibilityContentSizeCategory",
                  false))
    object.setBoolean("UIAdjustsImageSizeForAccessibilityContentSizeCategory",
                      true);

  setOwnConstraints(node, object, builder);
}

} // namespace uikit
