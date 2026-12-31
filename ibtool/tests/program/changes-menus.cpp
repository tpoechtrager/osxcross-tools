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

// Menus and connections.

#include "changes.h"

const std::vector<Attribute> MenuAttributes = {
    {"menu", "title", nullptr, "Other"},
    {"menu", "systemMenu", "x", "window"},
    {"menu", "key", "x", NoOther},
    {"modifierMask", "key", "x", NoOther},
    {"string", "key", "x", NoOther},
    {"modifierMask", "shift", "NO", Removed},
    {"modifierMask", "control", "NO", Removed},
    {"modifierMask", "option", "NO", Removed},
    {"modifierMask", "command", "NO", Removed},
    {"menuItem", "title", nullptr, "Other"},
    {"menuItem", "keyEquivalent", nullptr, "z"},
    {"menuItem", "identifier", "", "other"},
    {"menuItem", "tag", "x", "8"},
    {"menuItem", "enabled", "YES", Removed},
    {"menuItem", "alternate", "NO", Removed},
    {"menuItem", "isSeparatorItem", "NO", Removed},
    {"menuItem", "hidden", "x", Removed},
    {"menuItem", "image", "x", NoOther},
    {"menuItem", "indentationLevel", "x", "1"},
    {"menuItem", "toolTip", "", "Other"},
    {"menu", "autoenablesItems", "x", Removed},
    {"attributedString", "key", "x", NoOther},
    {"outlet", "property", nullptr, "other"},
    {"outlet", "destination", "x", NoOther}, // has its own test
    {"action", "selector", nullptr, "other:"},
    {"action", "target", "x", NoOther}, // has its own test
    {"dictionary", "key", "x", NoOther},
    {"binding", "destination", "x", NoOther}, // has its own test
    {"binding", "name", "", "other"},
    {"binding", "keyPath", "", "other"},
    {"binding", "previousBinding", "x", Removed},
};
