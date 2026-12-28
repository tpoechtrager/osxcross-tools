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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_ANALYZE_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_ANALYZE_H

// The static analyzer of Clang: the steps of the action analyze and of
// RUN_CLANG_STATIC_ANALYZER, with the flags of a build log of Xcode 27.3.

#include <string>
#include <vector>

#include "settings/table.h"

namespace plan {

// True if the sources of a target with this table are analyzed.
bool isAnalyzed(const settings::Table &table, const std::string &language);

// The kind of the step: "Analyze" (deep) or "AnalyzeShallow".
std::string getAnalyzeKind(const settings::Table &table);

// The arguments that follow those of the compiler, for a source in
// 'language' with the CLANG_ANALYZER_* settings of the table.
std::vector<std::string> getAnalyzerFlags(const settings::Table &table,
                                          const std::string &language);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_ANALYZE_H
