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


#include "plan/analyze.h"

#include "common/base/util/text.h"

namespace plan {

bool isAnalyzed(const settings::Table &table, const std::string &language) {
  return table.isYes("RUN_CLANG_STATIC_ANALYZER") &&
         (language == "c" || language == "c++" ||
          language == "objective-c" || language == "objective-c++");
}

std::string getAnalyzeKind(const settings::Table &table) {
  return table.get("CLANG_STATIC_ANALYZER_MODE") == "deep" ? "Analyze"
                                                           : "AnalyzeShallow";
}

std::vector<std::string> getAnalyzerFlags(const settings::Table &table) {
  std::vector<std::string> flags = {"-D__clang_analyzer__"};

  const auto add = [&flags](const char *option, const std::string &value) {
    flags.insert(flags.end(), {"-Xclang", option, "-Xclang", value});
  };

  flags.insert(flags.end(), {"-Xclang", "-analyzer-output=plist-multi-file"});
  add("-analyzer-config", "report-in-main-source-file=true");

  if (getAnalyzeKind(table) == "AnalyzeShallow")
    add("-analyzer-config", "mode=shallow");

  add("-analyzer-config", "nullability:NoDiagnoseCallsToSystemHeaders=true");

  for (const char *checker : {"UncheckedReturn", "getpw", "gets", "mkstemp",
                              "mktemp"})
    add("-analyzer-checker",
        std::string("security.insecureAPI.") + checker);

  add("-analyzer-disable-checker", "security.insecureAPI.rand");
  add("-analyzer-disable-checker", "security.insecureAPI.strcpy");
  add("-analyzer-checker", "security.insecureAPI.vfork");
  return flags;
}

} // namespace plan
