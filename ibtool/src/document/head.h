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

#ifndef OSXCROSS_IBTOOL_DOCUMENT_HEAD_H
#define OSXCROSS_IBTOOL_DOCUMENT_HEAD_H

// The attributes of <document> and its <dependencies>.

#include <string>

#include "document/document.h"
#include "document/problems.h"

namespace document {

struct Head {
  Head()
      : storyboard(false), ios(false), direct(false), autolayout(false),
        safeAreas(false), colorMatched(false), launchScreen(false),
        hasToolsVersion(false), toolsVersion(0), toolsMinorVersion(false) {}

  bool storyboard;
  bool ios;
  // customObjectInstantitationMethod="direct"
  bool direct;
  bool autolayout; // of macOS: useAutolayout="YES"
  bool safeAreas;    // of iOS: useSafeAreas="YES"
  bool colorMatched; // of iOS
  bool launchScreen; // of iOS
  // The font file in <customFonts> of an iOS document; empty without one.
  std::string customFont;
  // The version of Xcode's Interface Builder of a macOS document: its first
  // number, and whether others follow it.
  bool hasToolsVersion;
  int64_t toolsVersion;
  bool toolsMinorVersion;
  // Whether the version is above 'version'; false without one.
  bool isNewerThan(int64_t version) const {
    return toolsVersion > version ||
           (toolsVersion == version && toolsMinorVersion);
  }
};

// False if this is not an interface document. What else is not supported goes
// into 'problems'.
bool readHead(const Document &document, Problems &problems, Head &head);

} // namespace document

#endif // OSXCROSS_IBTOOL_DOCUMENT_HEAD_H
