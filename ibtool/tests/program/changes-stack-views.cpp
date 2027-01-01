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

// Stack views, effect views, boxes, text styles and progress indicators.

#include "changes.h"

const std::vector<Attribute> StackViewAttributes = {
    // A vertical one has other alignments.
    {"stackView", "orientation", "x", NoOther},
    {"stackView", "alignment", "x", "top"},
    {"stackView", "distribution", "x", "fillEqually"},
    {"stackView", "spacing", "x", "7"},
    {"stackView", "horizontalStackHuggingPriority", "x", "500"},
    {"stackView", "verticalStackHuggingPriority", "x", "500"},
    {"stackView", "detachesHiddenViews", "x", Removed},
    {"stackView", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"edgeInsets", "key", "x", NoOther},
    {"edgeInsets", "top", "x", "3"},
    {"edgeInsets", "left", "x", "3"},
    {"edgeInsets", "bottom", "x", "3"},
    {"edgeInsets", "right", "x", "3"},
    {"integer", "value", "x", NoOther},
    {"real", "value", "x", NoOther},
    {"viewLayoutGuide", "key", "x", NoOther},
    {"windowCollectionBehavior", "key", "x", NoOther},
    {"windowCollectionBehavior", "fullScreenPrimary", "x", Removed},
    {"windowCollectionBehavior", "ignoresCycle", "x", Removed},
    {"windowStyleMask", "fullSizeContentView", "x", Removed},
    {"view", "alphaValue", "2", "0.25"},
    {"customView", "alphaValue", "2", "0.25"},
    {"font", "textStyle", "x", "body"},
    // The name has to be that of the style.
    {"font", "name", "x", NoOther},
    {"progressIndicator", "translatesAutoresizingMaskIntoConstraints", "x",
     NoOther},
    {"progressIndicator", "style", "x", "spinning"},
    {"progressIndicator", "maxValue", "x", "70"},
    {"progressIndicator", "minValue", "x", "5"},
    {"progressIndicator", "doubleValue", "x", "50"},
    {"progressIndicator", "hidden", "x", Removed},
    {"progressIndicator", "controlSize", "x", "mini"},
    {"progressIndicator", "bezeled", "x", Removed},
    {"progressIndicator", "indeterminate", "x", Removed},
    {"progressIndicator", "displayedWhenStopped", "x", Removed},
    // A spinning one of unknown length is refused without it.
    {"progressIndicator", "wantsLayer", "x", NoOther},
    {"progressIndicator", "horizontalHuggingPriority", "x", "700"},
    {"progressIndicator", "verticalHuggingPriority", "x", "700"},
    {"visualEffectView", "material", "x", "menu"},
    {"visualEffectView", "blendingMode", "x", "withinWindow"},
    {"visualEffectView", "state", "x", "inactive"},
    {"visualEffectView", "emphasized", "x", NoOther},
    {"visualEffectView", "customClass", nullptr, "Other"},
    {"visualEffectView", "hidden", "x", Removed},
    {"visualEffectView", "wantsLayer", "x", Removed},
    {"visualEffectView", "translatesAutoresizingMaskIntoConstraints", "x",
     NoOther},
    {"box", "boxType", "x", NoOther},
    {"box", "borderType", "x", "bezel"},
    {"box", "borderWidth", "21", "3"},
    {"box", "cornerRadius", "51", "6"},
    {"box", "title", nullptr, "Other"},
    {"box", "titlePosition", "x", NoOther},
    {"box", "autoresizesSubviews", "x", Removed},
    {"box", "transparent", "x", Removed},
    {"box", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"color", "white", "2", "0.75"},
    {"color", "red", "2", "0.75"},
    {"color", "alpha", "2", "0.5"},
};
