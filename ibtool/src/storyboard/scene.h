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

#ifndef OSXCROSS_IBTOOL_STORYBOARD_SCENE_H
#define OSXCROSS_IBTOOL_STORYBOARD_SCENE_H

// The scene of a macOS storyboard with the main menu, which is all that can
// be compiled: an application, custom objects, menus and the First Responder.

#include <vector>

#include "common/base/plist/plist.h"
#include "document/document.h"
#include "document/problems.h"

namespace storyboard {

// The name of the NIB with the application and the main menu.
const char *const MainMenuName = "MainMenu";

struct Scene {
  Scene() : application(nullptr), firstResponder(nullptr) {}

  // The application first, then the custom objects and menus, in the order
  // of the document.
  std::vector<const document::Node *> objects;
  const document::Node *application;
  const document::Node *firstResponder;
};

bool readScene(const document::Document &document,
               document::Problems &problems, Scene &scene);

// The Info.plist of a storyboard with only the main menu.
plist::Value makeInfo();

} // namespace storyboard

#endif // OSXCROSS_IBTOOL_STORYBOARD_SCENE_H
