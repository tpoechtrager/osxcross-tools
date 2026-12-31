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

// Stack views and text styles.

#include "changes.h"

const std::vector<Attribute> StackViewAttributes = {
    // A vertical one has other alignments.
    {"stackView", "orientation", "x", NoOther},
    {"stackView", "alignment", "x", "top"},
    {"stackView", "distribution", "x", "fillEqually"},
    {"stackView", "spacing", "x", "7"},
    // Both have to be equal.
    {"stackView", "horizontalStackHuggingPriority", "x", NoOther},
    {"stackView", "verticalStackHuggingPriority", "x", NoOther},
    {"stackView", "detachesHiddenViews", "x", Removed},
    {"stackView", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"font", "textStyle", "x", "body"},
    // The name has to be that of the style.
    {"font", "name", "x", NoOther},
};
