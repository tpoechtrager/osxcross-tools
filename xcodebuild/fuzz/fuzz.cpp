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

// libFuzzer targets for the parsers of xcodebuild. Each target is built
// into a program of its own (see Makefile), with -DFUZZ_TARGET_<NAME>.
// Errors in the input are fine; crashes, hangs and sanitizer reports are
// not.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/plist/plist.h"
#include "common/plist/openstep.h"
#include "program/options.h"
#include "project/project.h"
#include "project/scheme.h"
#include "project/workspace.h"
#include "settings/assignment.h"
#include "settings/table.h"
#include "settings/xcconfig.h"
#include "xml/xml.h"

namespace {

// Nothing exists below this directory, so #include in an xcconfig and the
// locations of a workspace refer to missing files.
#define FUZZ_DIR "/nonexistent-osxcross-fuzz"

void fuzz(const std::string &text) {
  std::string error;

#if defined(FUZZ_TARGET_OPENSTEP)
  plist::Value value;
  plist::parseOpenStep(text, value, error);
#elif defined(FUZZ_TARGET_PLIST)
  plist::Value value;

  if (plist::parse(text, value)) {
    plist::Value copy;
    plist::parse(plist::writeXML(value), copy);
    plist::parse(plist::writeBinary(value), copy);
  }
#elif defined(FUZZ_TARGET_PROJECT)
  project::Project project;
  project::parseProject(text, std::string(FUZZ_DIR) + "/a.xcodeproj", project,
                        error);
#elif defined(FUZZ_TARGET_XML)
  xml::Element root;
  xml::parse(text, root, error);
#elif defined(FUZZ_TARGET_SCHEME)
  project::Scheme scheme;
  project::parseScheme(text, std::string(FUZZ_DIR) + "/a.xcscheme", scheme,
                       error);
#elif defined(FUZZ_TARGET_WORKSPACE)
  project::Workspace workspace;
  project::parseWorkspace(text, std::string(FUZZ_DIR) + "/a.xcworkspace",
                          workspace, error);
#elif defined(FUZZ_TARGET_XCCONFIG)
  settings::XCConfig config;
  settings::parseXCConfig(text, std::string(FUZZ_DIR) + "/a.xcconfig", config,
                          error);
#elif defined(FUZZ_TARGET_EXPAND)
  // The input is an xcconfig; every setting in it is evaluated, and so is
  // every value as a text of its own.
  settings::XCConfig config;

  if (!settings::parseXCConfig(text, std::string(FUZZ_DIR) + "/a.xcconfig",
                               config, error))
    return;

  settings::Table table;
  settings::ConditionValues conditions;
  conditions.set("sdk", "macosx26.0");
  conditions.set("arch", "arm64");
  conditions.set("config", "Debug");
  table.setConditionValues(conditions);

  for (const settings::Assignment &assignment : config.assignments)
    table.push(assignment);

  for (const std::string &name : table.getNames())
    table.get(name);

  for (const settings::Assignment &assignment : config.assignments)
    table.expand(assignment.value);
#elif defined(FUZZ_TARGET_OPTIONS)
  // The arguments are separated by new lines.
  std::vector<std::string> args;
  size_t start = 0;

  for (size_t end; (end = text.find('\n', start)) != std::string::npos;
       start = end + 1)
    args.push_back(text.substr(start, end - start));

  args.push_back(text.substr(start));
  program::Options options;

  if (program::parseOptions(args, options, error))
    program::checkOptions(options, error);
#else
#error "define FUZZ_TARGET_<NAME>"
#endif
}

} // unnamed namespace

// The name is the one that libFuzzer calls.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  fuzz(std::string(reinterpret_cast<const char *>(data), size));
  return 0;
}
