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
#include "uikit/colors.h"
#include "uikit/constraints.h"
#include "uikit/views.h"

namespace uikit {

void fillImageView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  if (!setViewValues(reader, object, builder))
    return;

  // Only views that the constraints lay out are measured.
  reader.expect("translatesAutoresizingMaskIntoConstraints", "NO");
  object.setBoolean("UIViewDoesNotTranslateAutoresizingMaskIntoConstraints",
                    true);
  // Right and bottom are flexible.
  object.setInteger("UIAutoresizingMask", 36);

  reader.expect("userInteractionEnabled", "NO");
  object.setBoolean("UIUserInteractionDisabled", true);
  const document::Choice modes[] = {
      {"scaleToFill", 0}, {"scaleAspectFit", 1}, {nullptr, 0}};
  if (const int64_t mode = reader.choice("contentMode", modes, 0))
    object.setInteger("UIContentMode", mode);
  if (reader.flag("clipsSubviews", false))
    object.setBoolean("UIClipsToBounds", true);
  if (reader.has("horizontalHuggingPriority") ||
      reader.has("verticalHuggingPriority")) {
    reader.expect("horizontalHuggingPriority", "251");
    reader.expect("verticalHuggingPriority", "251");
    object.setObject("UIViewContentHuggingPriority",
                     builder.getGraph().text("NSString", "{251, 251}"));
  }

  const std::string name = reader.text("image", "");
  if (name.empty())
    reader.refuseElement("without an image is not supported");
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
  object.setObject("UIImage", image);

  if (const document::Node *color = reader.child("color", "backgroundColor")) {
    const Color background = makeColor(*color, builder);
    if (background.kind == Color::NAMED)
      builder.getPass().problems.add(
          *color, "A named color is only supported in the view of a "
                  "controller.");
    object.setObject("UIBackgroundColor", background.object);
  }

  std::vector<const document::Node *> named;
  std::vector<resources::Object *> &constraints = builder.getConstraints(node);
  constraints = makeConstraints(node, {}, nullptr, builder, named);
  if (!constraints.empty())
    object.setObject("UIViewAutolayoutConstraints",
                     makeList(builder, constraints));
}

} // namespace uikit
