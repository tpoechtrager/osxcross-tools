/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_DISPLAY_DISPLAY_H
#define OSXCROSS_CODESIGN_DISPLAY_DISPLAY_H

// The text of codesign -d. The layout and the order of the lines are those
// of Apple's codesign on macOS 26; the first ad-hoc codesign of OSXCross
// compared them byte for byte for 154 files.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/codesign/signature/embedded.h"

namespace display {

// "Mach-O thin (arm64)" or "Mach-O universal (x86_64 arm64)".
std::string getFormat(const macho::Container &container);

struct Description {
  std::string executable;  // the real path of the file
  std::string format;      // getFormat(), or the format of a bundle
  // The Info.plist that slot 1 binds, as it is now.
  bool external;
  bool hasInfoPlist;
  util::Bytes infoPlistData;
  plist::Value infoPlist;
  // Set for signatures with a certificate: the common names of the
  // certificates from the signer up, the signing time, and the time of a
  // time-stamp token.
  std::vector<std::string> authorities;
  std::string signedTime;
  std::string timestamp;
  // The CodeResources of a bundle; empty for a single file.
  util::Bytes resources;
  // A bundle with the notarization ticket of stapler in
  // Contents/CodeResources.
  bool stapledTicket;
  // --deep: lists the nested code that 'resources' seals.
  bool listNested;

  Description()
      : external(false), hasInfoPlist(false), stapledTicket(false),
        listNested(false) {}
};

// The lines of codesign -d with -v repeated 'verbosity' times, for one
// architecture.
std::string describe(const Description &description,
                     const macho::Image &image,
                     const signature::EmbeddedSignature &embedded,
                     int verbosity);

// The entitlements as codesign -d --entitlements - prints them without
// --xml: "[Dict]", "[Key] name", "[Value]", "[Bool] true", ...
std::string formatEntitlements(const plist::Value &value);

// The entitlements as one line of XML, as codesign -d --entitlements -
// --xml prints them.
std::string formatEntitlementsXML(const plist::Value &value);

} // namespace display

#endif // OSXCROSS_CODESIGN_DISPLAY_DISPLAY_H
