/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SELECTION_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SELECTION_H

// Which targets the options select, and the request for their settings.

#include <string>
#include <vector>

#include "build/settings.h"
#include "program/options.h"
#include "program/test-plan.h"
#include "project/container.h"

namespace program {

struct SelectedTarget {
  const project::Project *project;
  const project::Target *target;
};

struct Selection {
  Selection() : scheme(nullptr), runnable() {}

  std::vector<SelectedTarget> targets;
  const project::Scheme *scheme; // with -scheme
  SelectedTarget runnable;       // what the scheme runs; else null pointers
  // The action build-for-testing, with the test plans of the scheme.
  bool forTesting = false;
  std::vector<TestPlan> testPlans;
  build::Request request;
  // The settings of the command line, as "Build settings from command
  // line:" shows them: -sdk with the canonical name of the SDK.
  std::vector<std::pair<std::string, std::string>> commandLineSettings;
  // Lines for stderr, such as the warning about a configuration that the
  // project does not have.
  std::vector<std::string> warnings;
};

// The request without what -sdk, SDKROOT= and Mac Catalyst add: the settings
// of a target with it say what the project itself asks for.
build::Request getProjectRequest(const build::Request &request);

// The architecture of this machine as Apple names it ("arm64" for
// aarch64).
std::string getNativeArch();

// Selects the targets: those of -target, all with -alltargets, those that
// the scheme builds for running with -scheme, else the first target of the
// project. False with a message if a target or the scheme does not exist.
// A configuration that the project does not have is replaced by its
// default configuration, with a warning unless a scheme is given, as
// Apple's xcodebuild does (measured with -showBuildSettings and builds).
// An -xcconfig file that does not exist is left out without a message.
bool selectTargets(const Options &options,
                   const project::Container &container,
                   Selection &selection, std::string &error);

// Applies -destination: "generic/platform=iOS" builds for any device of
// the platform, "platform=macOS,arch=x86_64" for the active architecture
// (arch if given, else that of this machine). The platform is that of an
// SDK that xcrun finds, by PLATFORM_DISPLAY_NAME. False with Apple's
// message if there is no such SDK.
bool applyDestination(const std::string &destination, Selection &selection,
                      std::string &error);

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_SELECTION_H
