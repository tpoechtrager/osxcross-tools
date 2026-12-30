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
#include "nib/frames.h"
#include "target/target.h"

namespace uikit {

// Fills 'frames' for the view of a controller and its subviews. The view gets
// the size of the screen; the subviews stay as in the document.
void layOut(const document::Document &document, const target::Target &target,
            const document::Node &view, document::Problems &problems,
            nib::Frames &frames);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_LAYOUT_H
