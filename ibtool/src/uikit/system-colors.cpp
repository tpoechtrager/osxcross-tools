/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "uikit/system-colors.h"

namespace uikit {

namespace {

const SystemColor SystemColors[] = {
    {"blackColor", true, 0, 0, 0, 1, true},
    {"clearColor", true, 0, 0, 0, 0, true},
    {"tableCellGroupedBackgroundColor", true, 1, 0, 0, 1, true},
    {"underPageBackgroundColor", false, 0.7098039216, 0.7176470588,
     0.7411764706, 1, true},
    {"whiteColor", true, 1, 0, 0, 1, true},
    {"darkTextColor", true, 0, 0, 0, 1, false},
    {"groupTableViewBackgroundColor", false, 0.9490196078, 0.9490196078,
     0.968627451, 1, false},
    {"labelColor", true, 0, 0, 0, 1, false},
    {"lightTextColor", true, 1, 0, 0, 0.6, false},
    {"linkColor", false, 0, 0.4784313725, 1, 1, false},
    {"opaqueSeparatorColor", false, 0.7764705882, 0.7764705882, 0.7843137255, 1,
     false},
    {"placeholderTextColor", false, 0.2352941176, 0.2352941176, 0.262745098,
     0.2980392157, false},
    {"quaternaryLabelColor", false, 0.2352941176, 0.2352941176, 0.262745098,
     0.1764705882, false},
    {"quaternarySystemFillColor", false, 0.4549019608, 0.4549019608,
     0.5019607843, 0.08, false},
    {"scrollViewTexturedBackgroundColor", false, 0.4352941176, 0.4431372549,
     0.4745098039, 1, false},
    {"secondaryLabelColor", false, 0.2352941176, 0.2352941176, 0.262745098, 0.6,
     false},
    {"secondarySystemBackgroundColor", false, 0.9490196078, 0.9490196078,
     0.968627451, 1, false},
    {"secondarySystemFillColor", false, 0.4705882353, 0.4705882353,
     0.5019607843, 0.16, false},
    {"secondarySystemGroupedBackgroundColor", true, 1, 0, 0, 1, false},
    {"separatorColor", false, 0.2352941176, 0.2352941176, 0.262745098, 0.12,
     false},
    {"systemBackgroundColor", true, 1, 0, 0, 1, false},
    {"systemBlueColor", false, 0, 0.5333333333, 1, 1, false},
    {"systemBrownColor", false, 0.6745098039, 0.4980392157, 0.368627451, 1,
     false},
    {"systemCyanColor", false, 0, 0.7529411765, 0.9098039216, 1, false},
    {"systemFillColor", false, 0.4705882353, 0.4705882353, 0.5019607843, 0.2,
     false},
    {"systemGray2Color", false, 0.6823529412, 0.6823529412, 0.6980392157, 1,
     false},
    {"systemGray3Color", false, 0.7803921569, 0.7803921569, 0.8, 1, false},
    {"systemGray4Color", false, 0.8196078431, 0.8196078431, 0.8392156863, 1,
     false},
    {"systemGray5Color", false, 0.8980392157, 0.8980392157, 0.9176470588, 1,
     false},
    {"systemGray6Color", false, 0.9490196078, 0.9490196078, 0.968627451, 1,
     false},
    {"systemGrayColor", false, 0.5568627451, 0.5568627451, 0.5764705882, 1,
     false},
    {"systemGreenColor", false, 0.2039215686, 0.7803921569, 0.3490196078, 1,
     false},
    {"systemGroupedBackgroundColor", false, 0.9490196078, 0.9490196078,
     0.968627451, 1, false},
    {"systemIndigoColor", false, 0.3803921569, 0.3333333333, 0.9607843137, 1,
     false},
    {"systemMintColor", false, 0, 0.7843137255, 0.7019607843, 1, false},
    {"systemOrangeColor", false, 1, 0.5529411765, 0.1568627451, 1, false},
    {"systemPinkColor", false, 1, 0.1764705882, 0.3333333333, 1, false},
    {"systemPurpleColor", false, 0.7960784314, 0.1882352941, 0.8784313725, 1,
     false},
    {"systemRedColor", false, 1, 0.2196078431, 0.2352941176, 1, false},
    {"systemTealColor", false, 0, 0.7647058824, 0.8156862745, 1, false},
    {"systemYellowColor", false, 1, 0.8, 0, 1, false},
    {"tertiaryLabelColor", false, 0.2352941176, 0.2352941176, 0.262745098,
     0.2980392157, false},
    {"tertiarySystemBackgroundColor", true, 1, 0, 0, 1, false},
    {"tertiarySystemFillColor", false, 0.462745098, 0.462745098, 0.5019607843,
     0.12, false},
    {"tertiarySystemGroupedBackgroundColor", false, 0.9490196078, 0.9490196078,
     0.968627451, 1, false},
    {"tintColor", false, 0, 0.5333333333, 1, 1, false},
    {"viewFlipsideBackgroundColor", false, 0.1215686275, 0.1294117647,
     0.1411764706, 1, true},
};

} // unnamed namespace

const SystemColor *findSystemColor(const std::string &name) {
  for (const SystemColor &color : SystemColors)
    if (name == color.name)
      return &color;
  return nullptr;
}

} // namespace uikit
