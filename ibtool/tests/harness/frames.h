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

#ifndef OSXCROSS_IBTOOL_TESTS_HARNESS_FRAMES_H
#define OSXCROSS_IBTOOL_TESTS_HARNESS_FRAMES_H

// The one tolerance of frames. With constraints, Apple's ibtool writes the
// frames that Auto Layout computes, and ibtool writes those of the document.
// Whether a NIB with such frames loads as Apple's does is left to the load
// check (tests/mac/load.m).

#include <string>
#include <vector>

#include "harness/nib-model.h"

namespace harness {

struct Frame {
  double x, y, width, height;
};

// An element with a frame and those of the elements in it.
struct View {
  std::string name; // of the element
  std::string key;  // its key, empty for one of <subviews>
  Frame frame;
  std::vector<View> views;
};

// The views of the XIB at 'path' that are in no other one, in its order.
// False, so that nothing is tolerated, if it has no constraint that is not a
// placeholder, an element with two frames or cannot be read.
bool readFrames(const std::string &path, std::vector<View> &views);

// Gives views of 'reference' the frame value of 'ours', where ours is exactly
// the frame of the view in 'views'; returns how many. Each element has to have
// one object, in both archives the same one: an object of its class at its
// place below the object of the element around it.
size_t tolerateFrames(const std::vector<View> &views, Tree &reference,
                      const Tree &ours);

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_FRAMES_H
