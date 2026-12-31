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

// NSVisualEffectView.

#include <string>

#include "appkit/elements.h"

namespace appkit {

namespace {

const document::Choice Materials[] = {{"appearanceBased", 0},
                                      {"light", 1},
                                      {"dark", 2},
                                      {"titlebar", 3},
                                      {"selection", 4},
                                      {"menu", 5},
                                      {"popover", 6},
                                      {"sidebar", 7},
                                      {"mediumLight", 8},
                                      {"ultraDark", 9},
                                      {"headerView", 10},
                                      {"sheet", 11},
                                      {"windowBackground", 12},
                                      // Measured, though AppKit has 13.
                                      {"hudWindow", 0},
                                      {"fullScreenUI", 15},
                                      {"toolTip", 17},
                                      {"contentBackground", 18},
                                      {"underWindowBackground", 21},
                                      {"underPageBackground", 22},
                                      {nullptr, 0}};

// Whether macOS has the material before 10.14. For a target below that,
// Apple's ibtool writes the NIB of a document with another one, or with an
// appearance, as a folder of two archives, which is not supported.
bool isOldMaterial(int64_t material) {
  return material <= 9;
}

} // unnamed namespace

void fillVisualEffectView(document::Reader &reader, resources::Object &object,
                          nib::Builder &builder) {
  fillView(reader, object, builder);

  const document::Choice blending[] = {
      {"behindWindow", 0}, {"withinWindow", 1}, {nullptr, 0}};
  const document::Choice states[] = {{"followsWindowActiveState", 0},
                                     {"active", 1},
                                     {"inactive", 2},
                                     {nullptr, 0}};
  // Others give the view an NSAppearance, which is not supported.
  const document::Choice appearances[] = {{"inheritedVibrantLight", 8},
                                          {nullptr, 0}};
  const int64_t material = reader.choice("material", Materials, 0);
  const int64_t appearance =
      reader.choice("appearanceType", appearances, 0);
  if (builder.getPass().target.deployment < target::Version(10, 14)) {
    if (!isOldMaterial(material))
      reader.refuse("material");
    if (appearance)
      reader.refuse("appearanceType");
  }
  // Has no effect.
  reader.flag("emphasized", false);
  object.setInteger("NSVisualEffectViewBlendingMode",
                    reader.choice("blendingMode", blending, 0));
  object.setInteger("NSVisualEffectViewState",
                    reader.choice("state", states, 0));
  object.setObject("NSVisualEffectViewMaskImage", nullptr);
  object.setInteger("NSVisualEffectViewMaterial", material);
  object.setInteger("IBVisualEffectViewExternalMaterial", material);
  object.setInteger("IBVisualEffectViewAppearanceType", appearance);
}

} // namespace appkit
