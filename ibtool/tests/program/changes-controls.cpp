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

// The attributes of windows, controls and their cells.

#include "changes.h"

const std::vector<Attribute> ControlAttributes = {
    {"document", "customObjectInstantitationMethod", "x", Removed},
    {"window", "title", nullptr, "Other"},
    {"window", "allowsToolTipsWhenApplicationIsInactive", "x", Removed},
    {"window", "autorecalculatesKeyViewLoop", "x", Removed},
    {"window", "releasedWhenClosed", "x", Removed},
    {"window", "animationBehavior", "x", NoOther}, // no effect
    {"windowStyleMask", "key", "x", NoOther},
    {"windowStyleMask", "titled", "NO", Removed},
    {"windowStyleMask", "closable", "NO", Removed},
    {"windowStyleMask", "miniaturizable", "NO", Removed},
    {"windowStyleMask", "resizable", "NO", Removed},
    {"windowPositionMask", "key", "x", NoOther},
    {"windowPositionMask", "leftStrut", "NO", Removed},
    {"windowPositionMask", "rightStrut", "NO", Removed},
    {"windowPositionMask", "topStrut", "NO", Removed},
    {"windowPositionMask", "bottomStrut", "NO", Removed},
    {"autoresizingMask", "flexibleMinX", "NO", Removed},
    {"autoresizingMask", "flexibleMaxX", "NO", Removed},
    {"autoresizingMask", "flexibleMinY", "NO", Removed},
    {"autoresizingMask", "flexibleMaxY", "NO", Removed},
    {"button", "verticalHuggingPriority", "0", "700"},
    {"textField", "verticalHuggingPriority", "0", "700"},
    {"buttonCell", "key", "x", NoOther},
    {"buttonCell", "type", "x", NoOther},
    {"buttonCell", "title", nullptr, "Other"},
    {"buttonCell", "bezelStyle", "x", "regularSquare"},
    {"buttonCell", "alignment", "x", "left"},
    {"buttonCell", "borderStyle", "x", Removed},
    {"buttonCell", "imageScaling", "x", "proportionallyUpOrDown"},
    {"buttonCell", "inset", "7", "0"},
    {"behavior", "key", "x", NoOther},
    {"behavior", "pushIn", "NO", NoOther},
    {"behavior", "lightByBackground", "NO", NoOther},
    {"behavior", "lightByGray", "NO", NoOther},
    {"font", "key", "x", NoOther},
    {"font", "metaFont", "x", "smallSystem"},
    {"textFieldCell", "key", "x", NoOther},
    {"textFieldCell", "scrollable", "x", Removed},
    {"textFieldCell", "lineBreakMode", "x", "charWrapping"},
    {"textFieldCell", "selectable", "x", NoOther}, // set by "editable" too
    {"textFieldCell", "editable", "x", Removed},
    {"textFieldCell", "sendsActionOnEndEditing", "x", Removed},
    {"textFieldCell", "borderStyle", "x", "border"},
    {"textFieldCell", "drawsBackground", "x", Removed},
    {"color", "catalog", "x", NoOther},
    {"imageView", "horizontalHuggingPriority", "0", "700"},
    {"imageView", "verticalHuggingPriority", "0", "700"},
    {"imageView", "propertyAccessControl", "x", NoOther}, // no effect
    {"imageCell", "key", "x", NoOther},
    {"image", "width", "x", NoOther}, // no effect for one of the system
    {"image", "height", "x", NoOther},
    {"imageCell", "image", "x", NoOther},
    {"imageCell", "alignment", "x", "right"},
    {"imageCell", "refusesFirstResponder", "x", Removed},
    {"imageCell", "animates", "x", Removed},
    {"imageCell", "imageScaling", "x", "axesIndependently"},
    {"imageCell", "imageFrameStyle", "x", Removed},
    {"imageCell", "imageAlignment", "x", Removed},
    {"imageCell", "editable", "x", Removed},
};
