/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_APPKIT_STORYBOARD_H
#define OSXCROSS_IBTOOL_APPKIT_STORYBOARD_H

// The storyboards of macOS: the scene of the application, and view
// controllers with their view, also as the content of a window controller.

#include <vector>

#include "document/document.h"
#include "document/problems.h"
#include "nib/builder.h"
#include "nib/result.h"
#include "storyboard/scene.h"

namespace appkit {

// 'nib' is what all NIBs of the pass share; its frames are filled here.
bool compileStoryboard(const nib::Pass &pass, nib::Frames &frames,
                       nib::Result &result);

// Refuses the views of a view controller that are not supported.
void checkViews(const document::Node &view, document::Problems &problems);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_STORYBOARD_H
