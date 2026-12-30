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

#ifndef OSXCROSS_IBTOOL_UIKIT_SCENE_H
#define OSXCROSS_IBTOOL_UIKIT_SCENE_H

// The one scene of a launch screen: a view controller and its view.

#include "common/base/plist/plist.h"
#include "document/document.h"
#include "document/head.h"
#include "document/problems.h"

namespace uikit {

struct Scene {
  Scene() : controller(nullptr), view(nullptr) {}

  const document::Node *controller;
  const document::Node *view;
};

bool readScene(const document::Document &document, const document::Head &head,
               document::Problems &problems, Scene &scene);

plist::Value makeStoryboardInfo(const std::string &controllerNib);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_SCENE_H
