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

// Constraints.

#include "changes.h"

const std::vector<Attribute> ConstraintAttributes = {
    {"constraint", "firstItem", "x", NoOther},
    {"constraint", "secondItem", "x", NoOther},
    {"constraint", "firstAttribute", "x", NoOther},
    {"constraint", "secondAttribute", "x", NoOther},
    {"constraint", "multiplier", "x", "0.625"},
    // A placeholder keeps its constant of 11: nothing of it has an effect.
    {"constraint", "constant", "x", "11"},
    {"constraint", "priority", "1001", "999"},
    {"constraint", "relation", "x", Removed},
    // Without it the constant is the number, which is 0.
    {"constraint", "symbolic", "x", Removed},
    {"constraint", "placeholder", "x", Removed},
    {"customView", "translatesAutoresizingMaskIntoConstraints", "x",
     Removed},
    {"button", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"textField", "translatesAutoresizingMaskIntoConstraints", "x",
     Removed},
    {"secureTextField", "translatesAutoresizingMaskIntoConstraints", "x",
     NoOther},
    {"comboBox", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"searchField", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"matrix", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"segmentedControl", "translatesAutoresizingMaskIntoConstraints", "x",
     NoOther},
    {"slider", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"stepper", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
};
