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

// The frames of the views of the XIB at 'path', in its order. False, so that
// nothing is tolerated, if it has no constraint that is not a placeholder or
// cannot be read.
bool readFrames(const std::string &path, std::vector<Frame> &frames);

// Gives views of 'reference' the frame value of 'ours', where ours is exactly
// the frame of the view in 'frames'; returns how many. A view is found by its
// place in NSObjectsKeys, which has to have as many views as 'frames'.
size_t tolerateFrames(const std::vector<Frame> &frames, Tree &reference,
                      const Tree &ours);

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_FRAMES_H
