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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_FORMATS_RESOURCES_APP_ICON_H
#define OSXCROSS_COMMON_FORMATS_RESOURCES_APP_ICON_H

// App icon sets of asset catalogs (<name>.appiconset): Contents.json lists
// the images with their idiom, size in points and scale.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"

namespace resources {

struct IconImage {
  std::string idiom;    // "mac", "iphone", "ipad", "universal", ...
  std::string platform; // "ios" for some universal images
  std::string size;     // "16x16"; empty if it has none
  int scale;            // 1 without a "scale"
  std::string filename; // in the folder of the set; empty for no image
  bool hasAppearance;   // a dark or tinted variant
};

bool parseIconSet(const std::string &contents, std::vector<IconImage> &images,
                  std::string &error);

// What the icon of an app consists of on one platform.
struct IconSelection {
  struct File {
    std::string source; // in the folder of the set
    std::string name;   // next to the program; empty for an image of icns
    std::string type;   // the .icns type, for macOS
    unsigned pixels;    // width and height that the image must have
  };

  std::vector<File> files;
  plist::Value infoPlist; // DICT of the keys for the Info.plist
  // Only a single large image for iOS, which would have to be scaled.
  bool needsScaling = false;
};

// Chooses the images of the icon set "name" for "macosx" or for "iphoneos" or
// "iphonesimulator". For iOS, iphone and ipad say which device families the
// app supports. The keys are those that Apple's actool writes; the files for
// iOS are the sizes of the icon on the home screen (60, 76, 83.5 points).
IconSelection selectAppIcon(const std::vector<IconImage> &images,
                            const std::string &name,
                            const std::string &platform, bool iphone,
                            bool ipad);

} // namespace resources

#endif // OSXCROSS_COMMON_FORMATS_RESOURCES_APP_ICON_H
