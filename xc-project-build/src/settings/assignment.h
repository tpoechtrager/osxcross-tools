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


#ifndef OSXCROSS_XC_PROJECT_BUILD_SETTINGS_ASSIGNMENT_H
#define OSXCROSS_XC_PROJECT_BUILD_SETTINGS_ASSIGNMENT_H

// Assignments of build settings, as in .xcconfig files and in the
// buildSettings of project.pbxproj:
//
//   OTHER_LDFLAGS = -lz
//   OTHER_LDFLAGS[sdk=macosx*][arch=x86_64] = $(inherited) -Wl,-no_pie
//
// A condition names a parameter (sdk, arch, config, variant, ...) and a
// pattern in which '*' matches any sequence of characters. Several
// conditions are written one after the other, each in its own brackets. A
// comma inside the brackets is part of the pattern: Apple's xcodebuild
// never applies [sdk=macosx*,arch=x86_64].

#include <string>
#include <vector>

namespace settings {

struct Condition {
  std::string parameter;
  std::string pattern;
};

struct Assignment {
  std::string name;
  std::vector<Condition> conditions;
  std::string value;
  std::string origin; // where it comes from, for messages: "a.xcconfig:3"
};

// The values that conditions are matched against, such as "sdk" ->
// "macosx26.0", "arch" -> "arm64", "config" -> "Debug". A condition on a
// parameter without a value matches only with the pattern "*".
struct ConditionValues {
  std::vector<std::pair<std::string, std::string>> values;

  void set(const std::string &parameter, const std::string &value);
  // nullptr if the parameter has no value.
  const std::string *get(const std::string &parameter) const;
};

bool isSettingName(const std::string &name);

// Splits "NAME[cond=value][...]" into the name and the conditions. False if
// the name is not a setting name or a condition is malformed. Like Xcode,
// this allows blanks between the parts and conditions on any parameter only
// for .xcconfig files (xcconfig); elsewhere, the parameters are sdk, arch,
// config and variant. The pattern keeps its blanks.
bool parseKey(const std::string &key, bool xcconfig, Assignment &assignment);

// '*' matches any sequence of characters, also an empty one, and '?' one
// character.
bool matchPattern(const std::string &pattern, const std::string &text);

// True if every condition matches.
bool matchConditions(const std::vector<Condition> &conditions,
                     const ConditionValues &values);

} // namespace settings

#endif // OSXCROSS_XC_PROJECT_BUILD_SETTINGS_ASSIGNMENT_H
