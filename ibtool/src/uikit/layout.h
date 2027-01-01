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

#ifndef OSXCROSS_IBTOOL_UIKIT_LAYOUT_H
#define OSXCROSS_IBTOOL_UIKIT_LAYOUT_H

#include "document/document.h"
#include "document/problems.h"
#include "document/reader.h"
#include "nib/frames.h"
#include "target/target.h"

namespace uikit {

// The <adaptation> of a <device>, which only the editor uses. "fullscreen" is
// the one that was measured.
void readAdaptation(document::Reader &device, document::Problems &problems);

// The attributes of a <device> that only decide how the editor shows the
// document (measured: no change, also for a storyboard).
void readDeviceDisplay(document::Reader &device);

// <accessibilityOverrides>, with which the editor shows another size of the
// text (measured: no change with each of its values).
void readAccessibilityOverrides(document::Reader &root,
                                document::Problems &problems);

// The simulated bars of the editor around a view or controller, which change
// nothing.
void readSimulatedBars(document::Reader &reader, document::Problems &problems);

// The size that a controller has of its own in place of that of the screen.
// False without one.
bool readFreeformSize(const document::Node &controller,
                      document::Problems &problems, double &width,
                      double &height);

// Reads the <device> of a storyboard without a view of a controller, which
// changes nothing then.
void readUnusedDevice(const document::Document &document,
                      const target::Target &target,
                      document::Problems &problems);

// Gives the view of a controller the size of the screen in 'frames', or that
// of 'container', the <containerView> that the controller is embedded in. The
// views in it keep their frames, and one that Apple's ibtool would move or
// resize is a problem.
void sizeControllerView(const document::Document &document,
                        const target::Target &target,
                        const document::Node &view,
                        const document::Node *container,
                        document::Problems &problems, nib::Frames &frames);

// A view at the top of a XIB keeps its own size from iOS 17.0 on. Before that
// it gets the size of the screen, unless the document gives it a size of its
// own, and what that does to the views in it is not measured. So then it is a
// problem if the two sizes differ.
void layOutTopView(const document::Document &document,
                   const target::Target &target, const document::Node &view,
                   const nib::Frames &frames, document::Problems &problems);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_LAYOUT_H
