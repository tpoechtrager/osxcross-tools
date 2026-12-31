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

// Views, colors and images.

#include "changes.h"

const std::vector<Attribute> ViewAttributes = {
    {"viewControllerLayoutGuide", "type", "x", NoOther},
    {"viewLayoutGuide", "key", "x", NoOther},
    {"view", "key", "x", NoOther},
    {"view", "customClass", nullptr, "Other"},
    {"view", "customModule", nullptr, "Other"},
    {"view", "customModuleProvider", "x", NoOther},
    {"view", "contentMode", "x", NoOther},
    {"imageView", "clipsSubviews", "x", Removed},
    {"imageView", "userInteractionEnabled", "YES", NoOther},
    {"imageView", "contentMode", "x", "scaleAspectFit"},
    {"imageView", "horizontalHuggingPriority", "250", NoOther},
    {"imageView", "verticalHuggingPriority", "250", NoOther},
    {"imageView", "image", "", NoOther},
    {"imageView", "translatesAutoresizingMaskIntoConstraints", "YES",
     NoOther},
    {"rect", "key", "x", NoOther},
    {"rect", "x", "a", "7"},
    {"rect", "y", "a", "7"},
    {"rect", "width", "-1", "7"},
    {"rect", "height", "-1", "7"},
    {"autoresizingMask", "key", "x", NoOther},
    {"autoresizingMask", "widthSizable", "NO", NoOther},
    {"autoresizingMask", "heightSizable", "NO", NoOther},
    {"color", "key", "x", NoOther},
    {"color", "name", "x", NoOther},
    {"color", "systemColor", "x", NoOther},
    {"color", "colorSpace", "x", NoOther},
    {"color", "customColorSpace", "x", NoOther},
    {"color", "white", "2", "0.25"},
    {"color", "red", "2", "0.25"},
    {"color", "green", "2", "0.25"},
    {"color", "blue", "2", "0.25"},
    {"color", "alpha", "2", "0.25"},
    {"image", "name", "x", NoOther},
    {"namedColor", "name", "x", NoOther},
    {"systemColor", "name", "x", NoOther},
    {"tabViewItem", "label", nullptr, "Other"},
    {"tabViewItem", "identifier", nullptr, "Other"},
    {"tabView", "initialItem", "x", NoOther},
    {"tabView", "drawsBackground", "x", Removed},
    {"tabView", "allowsTruncatedLabels", "x", Removed},
    // Other tabs leave the selected view in another place.
    {"tabView", "type", "x", NoOther},
    {"tabView", "controlSize", "x", NoOther},
    {"tabView", "focusRingType", "x", Removed},
    {"tabView", "wantsLayer", "x", Removed},
    {"tabView", "customClass", nullptr, "Other"},
    {"tabView", "customModule", nullptr, "Other"},
    {"tabView", "customModuleProvider", "x", NoOther},
    {"splitView", "customClass", nullptr, "Other"},
    {"splitView", "customModule", nullptr, "Other"},
    {"splitView", "customModuleProvider", "x", NoOther},
    {"splitView", "focusRingType", "x", Removed},
    {"splitView", "wantsLayer", "x", Removed},
    {"splitView", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"splitView", "arrangesAllSubviews", "x", Removed},
    {"splitView", "autosaveName", nullptr, "Other"},
    // Another divider or direction leaves the views where they do not fit.
    {"splitView", "dividerStyle", "x", NoOther},
    {"splitView", "vertical", "x", NoOther},
};
