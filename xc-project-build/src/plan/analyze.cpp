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

#include <initializer_list>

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
  std::vector<std::string> flags;

  // One argument, as it is.
  const std::string defines = table.isDefined("CLANG_ANALYZER_DEFINES")
                                  ? table.get("CLANG_ANALYZER_DEFINES")
                                  : "-D__clang_analyzer__";

  if (!defines.empty())
    flags.push_back(defines);

  const auto pass = [&flags](const std::string &argument) {
    flags.insert(flags.end(), {"-Xclang", argument});
  };
  const auto add = [&pass](const char *option, const std::string &value) {
    pass(option);
    pass(value);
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
  const auto disableIfOff =
      [&](const char *setting, std::initializer_list<const char *> checkers) {
        if (isOff(setting)) {
          for (const char *checker : checkers)
            disable(checker);
        }
      };
  const bool objc =
      language == "objective-c" || language == "objective-c++";

  // The order is the one of Xcode.
  const std::string output = table.get("CLANG_ANALYZER_OUTPUT");

  if (output != "default")
    pass("-analyzer-output=" +
         (output.empty() ? "plist-multi-file" : output));

  if (!isOff("CLANG_ANALYZER_REPORT_MAIN_SOURCE_FILE"))
    configure("report-in-main-source-file=true");

  if (getAnalyzeKind(table) == "AnalyzeShallow")
    configure("mode=shallow");

  disableIfOff("CLANG_ANALYZER_DEADCODE_DEADSTORES", {"deadcode.DeadStores"});
  disableIfOff("CLANG_ANALYZER_OBJC_COLLECTIONS",
               {"osx.coreFoundation.containers.PointerSizedValues",
                "osx.cocoa.VariadicMethodTypes", "osx.cocoa.NilArg"});
  disableIfOff("CLANG_ANALYZER_OBJC_NSCFERROR",
               {"osx.coreFoundation.CFError", "osx.cocoa.NSError"});
  disableIfOff("CLANG_ANALYZER_OBJC_INCOMP_METHOD_TYPES",
               {"osx.cocoa.IncompatibleMethodTypes"});

  if (table.isYes("CLANG_ANALYZER_OSOBJECT_C_STYLE_CAST"))
    enable("optin.osx.OSObjectCStyleCast");

  disableIfOff("CLANG_ANALYZER_OBJC_UNUSED_IVARS", {"osx.cocoa.UnusedIvars"});
  disableIfOff("CLANG_ANALYZER_OBJC_GENERICS", {"osx.cocoa.ObjCGenerics"});

  // CLANG_ANALYZER_MALLOC is the old name and the default of the other one.
  const char *memory = table.isDefined("CLANG_ANALYZER_MEMORY_MANAGEMENT")
                           ? "CLANG_ANALYZER_MEMORY_MANAGEMENT"
                           : "CLANG_ANALYZER_MALLOC";
  disableIfOff(memory, {"unix.Malloc", "unix.MallocSizeof",
                        "unix.MismatchedDeallocator", "cplusplus.NewDelete"});

  disableIfOff("CLANG_ANALYZER_OBJC_RETAIN_COUNT",
               {"osx.cocoa.RetainCount", "osx.cocoa.ClassRelease"});
  disableIfOff("CLANG_ANALYZER_OBJC_ATSYNC", {"osx.cocoa.AtSync"});
  disableIfOff("CLANG_ANALYZER_OBJC_DEALLOC", {"osx.cocoa.Dealloc"});
  disableIfOff("CLANG_ANALYZER_GCD", {"osx.API"});

  // One argument for both settings, if one of them is NO.
  if (isOff("CLANG_ANALYZER_NULL_DEREFERENCE") ||
      isOff("CLANG_ANALYZER_DIVIDE_BY_ZERO")) {
    const auto silenced = [&table](const char *setting,
                                   const std::string &checker) {
      const std::string value = table.get(setting);

      if (value == "NO")
        return checker;

      // Xcode has no text for other values than YES and NO.
      return std::string(value.empty() || value == "YES" ? "." : "");
    };
    configure("silence-checkers=" +
              silenced("CLANG_ANALYZER_NULL_DEREFERENCE",
                       "core.NullDereference") +
              ";" +
              silenced("CLANG_ANALYZER_DIVIDE_BY_ZERO", "core.DivideZero"));
  }

  // Any value but the default, YES_NONAGGRESSIVE, drops this.
  const std::string nonnull = table.get("CLANG_ANALYZER_NONNULL");

  if (nonnull.empty() || nonnull == "YES_NONAGGRESSIVE")
    configure("nullability:NoDiagnoseCallsToSystemHeaders=true");
  else if (nonnull == "NO")
    disable("nullability");

  if (table.get("CLANG_ANALYZER_USE_AFTER_MOVE") == "YES")
    configure("cplusplus.Move:WarnOn=KnownsOnly");

  disableIfOff("CLANG_ANALYZER_USE_AFTER_MOVE", {"cplusplus.Move"});
  disableIfOff("CLANG_ANALYZER_MIG_CONVENTIONS", {"osx.MIG"});
  disableIfOff("CLANG_ANALYZER_NUMBER_OBJECT_CONVERSION",
               {"osx.NumberObjectConversion"});

  if (table.isYes("CLANG_ANALYZER_LOCALIZABILITY_NONLOCALIZED"))
    enable("optin.osx.cocoa.localizability.NonLocalizedStringChecker");

  if (table.isYes("CLANG_ANALYZER_LOCALIZABILITY_EMPTY_CONTEXT"))
    enable("optin.osx.cocoa.localizability."
           "EmptyLocalizationContextChecker");

  if (table.isYes("CLANG_ANALYZER_GCD_PERFORMANCE"))
    enable("optin.performance.GCDAntipattern");

  if (objc)
    disableIfOff("CLANG_ANALYZER_OBJC_SELF_INIT", {"osx.cocoa.SelfInit"});

  if (isOff("CLANG_ANALYZER_LIBKERN_RETAIN_COUNT"))
    configure("osx.cocoa.RetainCount:CheckOSObject=false");

  if (objc)
    disableIfOff("CLANG_ANALYZER_SECURITY_KEYCHAIN_API",
                 {"osx.SecKeychainAPI"});

  if (table.isYes("CLANG_ANALYZER_SECURITY_FLOATLOOPCOUNTER"))
    enable("security.FloatLoopCounter");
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
    pass(flag);

  return flags;
}

} // namespace plan
