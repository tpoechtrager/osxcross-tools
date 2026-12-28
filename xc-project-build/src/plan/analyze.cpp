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

#include <utility>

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

std::vector<std::string> getAnalyzerFlags(const settings::Table &table,
                                          const std::string &language) {
  std::vector<std::string> flags = {"-D__clang_analyzer__"};

  const auto add = [&flags](const char *option, const std::string &value) {
    flags.insert(flags.end(), {"-Xclang", option, "-Xclang", value});
  };
  const auto enable = [&add](const std::string &checker) {
    add("-analyzer-checker", checker);
  };
  const auto disable = [&add](const std::string &checker) {
    add("-analyzer-disable-checker", checker);
  };
  const auto configure = [&add](const std::string &value) {
    add("-analyzer-config", value);
  };
  // For the settings that are on unless they are NO.
  const auto isOff = [&table](const char *setting) {
    return table.get(setting) == "NO";
  };
  const bool objc =
      language == "objective-c" || language == "objective-c++";

  const std::string output = table.get("CLANG_ANALYZER_OUTPUT");
  flags.insert(flags.end(),
               {"-Xclang", "-analyzer-output=" +
                               (output.empty() ? "plist-multi-file" : output)});

  if (!isOff("CLANG_ANALYZER_REPORT_MAIN_SOURCE_FILE"))
    configure("report-in-main-source-file=true");

  if (getAnalyzeKind(table) == "AnalyzeShallow")
    configure("mode=shallow");

  if (isOff("CLANG_ANALYZER_DEADCODE_DEADSTORES"))
    disable("deadcode.DeadStores");

  if (isOff("CLANG_ANALYZER_GCD"))
    disable("osx.API");

  if (isOff("CLANG_ANALYZER_MALLOC") ||
      isOff("CLANG_ANALYZER_MEMORY_MANAGEMENT")) {
    for (const char *checker : {"unix.Malloc", "unix.MallocSizeof",
                                "unix.MismatchedDeallocator",
                                "cplusplus.NewDelete"})
      disable(checker);
  }

  // Each of the two settings has its own silence-checkers, of which the
  // compiler would take only the last one.
  const bool divide = isOff("CLANG_ANALYZER_DIVIDE_BY_ZERO");
  const bool dereference = isOff("CLANG_ANALYZER_NULL_DEREFERENCE");

  if (divide || dereference)
    configure(std::string("silence-checkers=") +
              (dereference ? "core.NullDereference" : ".") + ";" +
              (divide ? "core.DivideZero" : "."));

  const std::pair<const char *, std::vector<const char *>> objcChecks[] = {
      {"CLANG_ANALYZER_OBJC_ATSYNC", {"osx.cocoa.AtSync"}},
      {"CLANG_ANALYZER_OBJC_COLLECTIONS",
       {"osx.coreFoundation.containers.PointerSizedValues",
        "osx.cocoa.VariadicMethodTypes", "osx.cocoa.NilArg"}},
      {"CLANG_ANALYZER_OBJC_DEALLOC", {"osx.cocoa.Dealloc"}},
      {"CLANG_ANALYZER_OBJC_GENERICS", {"osx.cocoa.ObjCGenerics"}},
      {"CLANG_ANALYZER_OBJC_INCOMP_METHOD_TYPES",
       {"osx.cocoa.IncompatibleMethodTypes"}},
      {"CLANG_ANALYZER_OBJC_NSCFERROR",
       {"osx.coreFoundation.CFError", "osx.cocoa.NSError"}},
      {"CLANG_ANALYZER_OBJC_RETAIN_COUNT",
       {"osx.cocoa.RetainCount", "osx.cocoa.ClassRelease"}},
      {"CLANG_ANALYZER_OBJC_UNUSED_IVARS", {"osx.cocoa.UnusedIvars"}},
  };

  for (const auto &check : objcChecks) {
    if (isOff(check.first)) {
      for (const char *checker : check.second)
        disable(checker);
    }
  }

  if (table.isYes("CLANG_ANALYZER_OSOBJECT_C_STYLE_CAST"))
    enable("optin.osx.OSObjectCStyleCast");

  // Any value but the default, YES_NONAGGRESSIVE, drops this.
  const std::string nonnull = table.get("CLANG_ANALYZER_NONNULL");

  if (nonnull.empty() || nonnull == "YES_NONAGGRESSIVE")
    configure("nullability:NoDiagnoseCallsToSystemHeaders=true");
  else if (nonnull == "NO")
    disable("nullability");

  if (table.isYes("CLANG_ANALYZER_GCD_PERFORMANCE"))
    enable("optin.performance.GCDAntipattern");

  if (isOff("CLANG_ANALYZER_LIBKERN_RETAIN_COUNT"))
    configure("osx.cocoa.RetainCount:CheckOSObject=false");

  if (table.isYes("CLANG_ANALYZER_LOCALIZABILITY_EMPTY_CONTEXT"))
    enable("optin.osx.cocoa.localizability."
           "EmptyLocalizationContextChecker");

  if (table.isYes("CLANG_ANALYZER_LOCALIZABILITY_NONLOCALIZED"))
    enable("optin.osx.cocoa.localizability.NonLocalizedStringChecker");

  if (isOff("CLANG_ANALYZER_MIG_CONVENTIONS"))
    disable("osx.MIG");

  if (isOff("CLANG_ANALYZER_NUMBER_OBJECT_CONVERSION"))
    disable("osx.NumberObjectConversion");

  if (objc && isOff("CLANG_ANALYZER_OBJC_SELF_INIT"))
    disable("osx.cocoa.SelfInit");

  if (table.isYes("CLANG_ANALYZER_SECURITY_FLOATLOOPCOUNTER"))
    enable("security.FloatLoopCounter");

  if (objc && isOff("CLANG_ANALYZER_SECURITY_KEYCHAIN_API"))
    disable("osx.SecKeychainAPI");

  if (table.isYes("CLANG_ANALYZER_USE_AFTER_MOVE"))
    configure("cplusplus.Move:WarnOn=KnownsOnly");
  else if (isOff("CLANG_ANALYZER_USE_AFTER_MOVE"))
    disable("cplusplus.Move");

  const auto insecure = [&](bool on, const char *function) {
    const std::string checker =
        std::string("security.insecureAPI.") + function;

    if (on)
      enable(checker);
    else
      disable(checker);
  };

  const char *prefix = "CLANG_ANALYZER_SECURITY_INSECUREAPI_";
  const auto name = [prefix](const char *suffix) {
    return std::string(prefix) + suffix;
  };
  const bool getpw = table.get(name("GETPW_GETS")) != "NO";
  const bool mkstemp = table.get(name("MKSTEMP")) != "NO";

  insecure(table.get(name("UNCHECKEDRETURN")) != "NO", "UncheckedReturn");
  insecure(getpw, "getpw");
  insecure(getpw, "gets");
  insecure(mkstemp, "mkstemp");
  insecure(mkstemp, "mktemp");
  insecure(table.isYes(name("RAND")), "rand");
  insecure(table.isYes(name("STRCPY")), "strcpy");
  insecure(table.get(name("VFORK")) != "NO", "vfork");

  if (table.isYes("CLANG_ANALYZER_SECURITY_BUFFER_OVERFLOW_EXPERIMENTAL"))
    enable("security.ArrayBound");

  for (const std::string &checker :
       table.getList("CLANG_ANALYZER_OTHER_CHECKERS"))
    enable(checker);

  for (const std::string &flag : table.getList("CLANG_ANALYZER_OTHER_FLAGS"))
    flags.push_back(flag);

  return flags;
}

} // namespace plan
