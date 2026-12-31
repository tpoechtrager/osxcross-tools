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

#include "uikit/gestures.h"

namespace uikit {

void fillTapRecognizer(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  // Only what differs from the usual value is in the NIB.
  if (!reader.flag("enabled", true))
    object.setBoolean("UIGestureRecognizer.disabled", true);
  if (!reader.flag("cancelsTouchesInView", true))
    object.setBoolean("UIGestureRecognizer.cancelsTouchesInView", false);
  if (reader.flag("delaysTouchesBegan", false))
    object.setBoolean("UIGestureRecognizer.delaysTouchesBegan", true);
  if (!reader.flag("delaysTouchesEnded", true))
    object.setBoolean("UIGestureRecognizer.delaysTouchesEnded", false);
  // Direct, indirect, pencil and pointer touches.
  object.setInteger("UIGestureRecognizer.allowedTouchTypes", 15);
  object.setBoolean("UIGestureRecognizer.requiresExclusiveTouchType", true);

  resources::Object *tap = graph.make("UITapRecognizer", "UITapRecognizer");
  const struct {
    const char *attribute, *key;
  } counts[] = {
      {"numberOfTapsRequired", "UITapRecognizer.numberOfTapsRequired"},
      {"numberOfTouchesRequired", "UITapRecognizer.numberOfTouchesRequired"}};
  for (const auto &count : counts) {
    const int64_t number = reader.integer(count.attribute, 1);
    if (number < 1)
      reader.refuse(count.attribute);
    else if (number > 1)
      tap->setInteger(count.key, number);
  }
  object.setObject("UITapGestureRecognizer._imp", tap);
}

} // namespace uikit
