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

// Gives the view of a controller the size of the screen in 'frames'; the views
// in it keep their frames.
void sizeControllerView(const document::Document &document,
                        const target::Target &target,
                        const document::Node &view,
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
