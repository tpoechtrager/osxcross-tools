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

// The safe area guide of a view. Declared in views.h.

#include "uikit/views.h"

#include <algorithm>

#include "uikit/guides.h"
#include "uikit/walk.h"

namespace uikit {

const document::Node *readSafeArea(document::Reader &reader,
                                   nib::Builder &builder) {
  const document::Node *guide = reader.child("viewLayoutGuide", "safeArea");
  if (!guide)
    return nullptr;
  document::Reader(*guide, builder.getPass().problems).requireID();
  if (!builder.getPass().head.safeAreas)
    reader.refuseElement("needs a safe area if and only if the document uses "
                         "safe areas");
  return guide;
}

void addSafeArea(const document::Node *guide, resources::Object &view,
                 const Content &content, Additions &additions,
                 nib::Builder &builder) {
  if (!guide)
    return;
  // A view lists its safe area only if one of its own constraints uses it.
  if (std::find(content.named.begin(), content.named.end(), guide) !=
      content.named.end())
    if (resources::Object *area = builder.findObject(*guide))
      view.setObject("UIViewLayoutGuides", makeList(builder, {area}));
  resources::Object *empty = makeEmptyGuide(builder);
  getNote(*guide, builder).listedAs = empty;
  additions.guides.push_back(empty);
}

} // namespace uikit
