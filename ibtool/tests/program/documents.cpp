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

#include "documents.h"

const std::vector<TestDocument> TestDocuments = {
    {"menus/menu.xib",
     "menus/menu-xib", false, false},
    {"menus/main.storyboard",
     "menus/main-storyboard", true, false},
    {"menus/submenus.storyboard",
     "menus/submenus-storyboard", true, false},
    {"windows/first.xib",
     "windows/first-xib", false, false},
    {"windows/images.xib",
     "windows/images-xib", false, false},
    {"windows/bindings.xib",
     "windows/bindings-xib", false, false},
    {"windows/buttons.xib",
     "windows/buttons-xib", false, false},
    {"windows/inputs.xib",
     "windows/inputs-xib", false, false},
    {"windows/matrix.xib",
     "windows/matrix-xib", false, false},
    {"windows/origin.xib",
     "windows/origin-xib", false, false},
    {"windows/sizes.xib",
     "windows/sizes-xib", false, false},
    {"windows/controls.xib",
     "windows/controls-xib", false, false},
    {"windows/panels.xib",
     "windows/panels-xib", false, false},
    {"windows/constraints.xib",
     "windows/constraints-xib", false, false},
    {"windows/aligned.xib",
     "windows/aligned-xib", false, false},
    {"windows/boxes.xib",
     "windows/boxes-xib", false, false},
    {"windows/stacked.xib",
     "windows/stacked-xib", false, false},
    {"windows/nested.xib",
     "windows/nested-xib", false, false},
    {"windows/colors.xib",
     "windows/colors-xib", false, false},
    {"windows/areas.xib",
     "windows/areas-xib", false, false},
    {"windows/guides.xib",
     "windows/guides-xib", false, false},
    {"windows/looks.xib",
     "windows/looks-xib", false, false},
    {"windows/oldlooks.xib",
     "windows/oldlooks-xib", false, false},
    {"windows/effects.xib",
     "windows/effects-xib", false, false},
    {"windows/scroll.xib",
     "windows/scroll-xib", false, false},
    {"windows/scrolls.xib",
     "windows/scrolls-xib", false, false},
    {"windows/splits.xib",
     "windows/splits-xib", false, false},
    {"windows/tabs.xib",
     "windows/tabs-xib", false, false},
    {"windows/texts.xib",
     "windows/texts-xib", false, false},
    {"launch/safearea.storyboard",
     "launch/safearea-storyboard", true, true},
    {"launch/guides.storyboard",
     "launch/guides-storyboard", true, true},
    {"launch/named.storyboard",
     "launch/named-storyboard", true, true},
    {"launch/colors.storyboard",
     "launch/colors-storyboard", true, true},
    {"launch/shared.storyboard",
     "launch/shared-storyboard", true, true},
    {"ios/views.xib",
     "ios/views-xib", false, true},
    {"ios/constraints.xib",
     "ios/constraints-xib", false, true},
};
