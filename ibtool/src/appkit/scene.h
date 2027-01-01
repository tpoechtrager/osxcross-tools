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

#ifndef OSXCROSS_IBTOOL_APPKIT_SCENE_H
#define OSXCROSS_IBTOOL_APPKIT_SCENE_H

// The scenes of a macOS storyboard: the one of the application, with custom
// objects, menus and the First Responder.

#include <vector>

#include "document/document.h"
#include "document/problems.h"
#include "storyboard/scene.h"

namespace appkit {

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

// The First Responder of a scene, which is not archived.
void readFirstResponder(const document::Node &node,
                        document::Problems &problems);

// Of the scene with the application.
bool readScene(const storyboard::Scene &from, document::Problems &problems,
               Scene &scene);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_SCENE_H
