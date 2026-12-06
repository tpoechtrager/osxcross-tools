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


#ifndef OSXCROSS_XCODEBUILD_PLAN_FLAGS_H
#define OSXCROSS_XCODEBUILD_PLAN_FLAGS_H

// The arguments of the compiler that the build settings name, in the order
// of Apple's build log.
//
// Apple's xcodebuild takes them from the options of its Clang
// specification: each option has a build setting and a default value
// that -showBuildSettings does not print. The defaults here are what the
// build logs of Xcode 26.6 show for a project that sets none of them.

#include <string>
#include <vector>

#include "settings/table.h"

namespace plan {

// The language of a source file, as the argument of -x.
enum Language {
  LANGUAGE_C,
  LANGUAGE_CXX,
  LANGUAGE_OBJC,
  LANGUAGE_OBJCXX,
  LANGUAGE_ASSEMBLER,
};

// The language for -x; false if the name is not one that is compiled.
bool parseLanguage(const std::string &name, Language &language);

// The argument of -x for a language.
std::string getLanguageName(Language language);

// GCC_OPTIMIZATION_LEVEL, or "s" if the project does not set it (the
// level of Apple's Release logs, whose -showBuildSettings does not list
// the setting).
std::string getOptimizationLevel(const settings::Table &table);

// The diagnostics options and warnings in front of -isysroot
// (afterSysroot is false) or behind it (afterSysroot is true).
std::vector<std::string> getWarningFlags(const settings::Table &table,
                                         Language language,
                                         bool afterSysroot);

// The language, module, optimization, debugging and visibility options
// that Xcode puts into the response file of a compile step.
std::vector<std::string> getLanguageFlags(const settings::Table &table,
                                          Language language);

} // namespace plan

#endif // OSXCROSS_XCODEBUILD_PLAN_FLAGS_H
