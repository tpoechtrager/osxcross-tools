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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_DISKUTIL_CREATE_CREATE_H
#define OSXCROSS_DISKUTIL_CREATE_CREATE_H

// diskutil image create: the defaults and what is printed, as Apple's tool of
// macOS 27 does it. The images are made by common/formats/diskimage/.

#include <cstdint>
#include <ostream>
#include <string>

#include "common/formats/diskimage/image-output.h"

namespace create {

struct FromRequest {
  FromRequest()
      : hasFormat(false), hasVolumeName(false), hasShadow(false),
        plist(false), verbose(false) {}

  std::string source;
  std::string image; // as given
  diskimage::OutputFormat format;
  bool hasFormat;
  bool hasVolumeName;
  std::string volumeName;
  bool hasShadow;
  bool plist;
  bool verbose;
};

struct BlankRequest {
  BlankRequest()
      : size(0), noFileSystem(false), hasFormat(false), plist(false),
        verbose(false) {}

  std::string image; // as given
  uint64_t size;     // in bytes
  bool noFileSystem;
  bool hasFormat; // "RAW", the only one
  std::string volumeName;
  bool plist;
  bool verbose;
};

struct Failure {
  Failure() : unsupported(false), creating(false) {}

  std::string message;
  bool unsupported; // Apple's tool can do it
  bool creating;    // after the command was accepted
};

// The format of --format in lower case: raw, udro, udzo, ulfo or ulmo.
bool parseFormat(const std::string &name, diskimage::OutputFormat &format);

// A size of --size: a number, also with a fraction, and a unit; bytes without
// one. False if it is none; a number too large to hold becomes UINT64_MAX.
bool parseSize(const std::string &text, uint64_t &bytes);

// 'out' gets the name of the image, 'err' the progress and warnings.
bool from(const FromRequest &request, std::ostream &out, std::ostream &err,
          Failure &failure);

bool blank(const BlankRequest &request, std::ostream &out, std::ostream &err,
           Failure &failure);

} // namespace create

#endif // OSXCROSS_DISKUTIL_CREATE_CREATE_H
