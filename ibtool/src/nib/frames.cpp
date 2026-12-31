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

#include "nib/frames.h"

#include "document/reader.h"

namespace nib {

void Frames::read(const document::Node &view, document::Problems &problems) {
  document::Reader reader(view, problems);
  const document::Node *node = reader.child("rect", "frame");
  if (!node)
    return;
  document::Reader frame(*node, problems);
  Rect rect;
  rect.x = frame.number("x", 0);
  rect.y = frame.number("y", 0);
  rect.width = frame.number("width", 0);
  rect.height = frame.number("height", 0);
  // A stack view without views and a scroller can have no width or height.
  const bool empty = (view.getName() == "stackView" ||
                      view.getName() == "scroller") &&
                     rect.width >= 0 && rect.height >= 0;
  if (!(rect.width > 0 && rect.height > 0) && !empty)
    frame.refuseElement("without a size is not supported");
  set(view, rect);
}

const Rect *Frames::find(const document::Node &view) const {
  const auto at = rects.find(view.getIndex());
  return at == rects.end() ? nullptr : &at->second;
}

} // namespace nib
