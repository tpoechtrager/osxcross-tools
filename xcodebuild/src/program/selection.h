/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#ifndef OSXCROSS_XCODEBUILD_PROGRAM_SELECTION_H
#define OSXCROSS_XCODEBUILD_PROGRAM_SELECTION_H

// Which targets the options select, and the request for their settings.

#include <string>
#include <vector>

#include "build/settings.h"
#include "program/options.h"
#include "project/container.h"

namespace program {

struct SelectedTarget {
  const project::Project *project;
  const project::Target *target;
};

struct Selection {
  Selection() : scheme(nullptr) {}

  std::vector<SelectedTarget> targets;
  const project::Scheme *scheme; // with -scheme
  build::Request request;
  // The settings of the command line, as "Build settings from command
  // line:" shows them: -sdk with the canonical name of the SDK.
  std::vector<std::pair<std::string, std::string>> commandLineSettings;
};

// The architecture of this machine as Apple names it ("arm64" for
// aarch64).
std::string getNativeArch();

// Selects the targets: those of -target, all with -alltargets, those that
// the scheme builds for running with -scheme, else the first target of the
// project. False with a message if a target, the scheme or the
// configuration does not exist.
bool selectTargets(const Options &options,
                   const project::Container &container,
                   Selection &selection, std::string &error);

} // namespace program

#endif // OSXCROSS_XCODEBUILD_PROGRAM_SELECTION_H
