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

#ifndef OSXCROSS_IBTOOL_NIB_FRAMES_H
#define OSXCROSS_IBTOOL_NIB_FRAMES_H

// The frames of the views, by their nodes. The layout of a platform fills the
// table before a NIB is built.

#include <map>

#include "document/document.h"
#include "document/problems.h"

namespace nib {

struct Rect {
  double x, y, width, height;
};

class Frames {
public:
  // Reads the <rect key="frame"> of 'view', if it has one. One without a size
  // is a problem unless it 'mayBeEmpty'.
  void read(const document::Node &view, bool mayBeEmpty,
            document::Problems &problems);
  void set(const document::Node &view, const Rect &rect) {
    rects[view.getIndex()] = rect;
  }
  // Null for a view without a frame.
  const Rect *find(const document::Node &view) const;

private:
  std::map<size_t, Rect> rects; // by the position in the document
};

} // namespace nib

#endif // OSXCROSS_IBTOOL_NIB_FRAMES_H
