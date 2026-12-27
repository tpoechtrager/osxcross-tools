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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_FLAGS_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_FLAGS_H

// The arguments of the compiler that the build settings name, in the order
// of Apple's build log.
//
// Apple's xcodebuild takes them from the options of its Clang
// specification: each option has a build setting and a default value
// that -showBuildSettings does not print. The defaults here are what the
// build logs of Xcode 26.6 show.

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

// GCC_OPTIMIZATION_LEVEL, or "s" if the project does not set it.
std::string getOptimizationLevel(const settings::Table &table);

// The arguments that the settings give, in the order of Xcode's
// specification, before the search paths. -target is not among them.
std::vector<std::string> getCompilerOptions(const settings::Table &table,
                                            Language language);

// The parts of the arguments of the link between which plan.cpp has others.
enum LinkPart {
  LINK_BEFORE_PATHS, // from -dynamiclib on
  LINK_AFTER_PATHS,  // from -filelist to the options of the executable
  LINK_OTHER,        // OTHER_LDFLAGS and similar settings
  LINK_ARCHIVE,      // for libtool, from -filelist on
};

// The arguments that the settings give to clang for the link.
std::vector<std::string> getLinkOptions(const settings::Table &table,
                                        LinkPart part);

// The arguments for the link of a target with sources in these languages
// that belong to options of the compiler, such as -fobjc-link-runtime. swift
// says that the target has Swift sources.
std::vector<std::string>
getLinkerDriverOptions(const settings::Table &table,
                       const std::vector<Language> &languages,
                       bool swift = false);

// Moves the arguments that Xcode keeps on the command line, such as the
// warnings, in front of those that it writes into a response file. The
// order decides, for example, whether -Wno-all in OTHER_CFLAGS wins.
std::vector<std::string>
sortCompilerArguments(const std::vector<std::string> &arguments);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_FLAGS_H
