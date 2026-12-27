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


#include "plan/swift-flags.h"

#include <algorithm>

#include "build/defaults.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "plan/flags.h"
#include "plan/plan.h"

namespace plan {
namespace {

void append(std::vector<std::string> &to,
            const std::vector<std::string> &from) {
  to.insert(to.end(), from.begin(), from.end());
}

// The value of a setting whose default is another one.
std::string getOr(const settings::Table &table, const std::string &name,
                  const std::string &other) {
  return table.isDefined(name) ? table.get(name) : table.get(other);
}

bool isYesOr(const settings::Table &table, const std::string &name,
             bool byDefault) {
  return table.isDefined(name) ? table.isYes(name) : byDefault;
}

bool isSwift6(const settings::Table &table) {
  return build::getSwiftLanguageVersion(table.get("SWIFT_VERSION")) == "6";
}

std::string getOptimization(const settings::Table &table) {
  const std::string level = table.get("SWIFT_OPTIMIZATION_LEVEL");
  return level.empty() ? "-O" : level;
}

// Where the default of an upcoming feature comes from.
enum FeatureDefault {
  DEFAULT_NO,
  // SWIFT_UPCOMING_FEATURE_6_0, the features of Swift 6.
  DEFAULT_SWIFT6,
  // Or SWIFT_APPROACHABLE_CONCURRENCY.
  DEFAULT_SWIFT6_OR_APPROACHABLE,
  DEFAULT_APPROACHABLE,
};

struct Feature {
  const char *setting; // after SWIFT_UPCOMING_FEATURE_
  const char *name;
  FeatureDefault byDefault;
  // Always on in Swift 6, which gets no flag.
  bool inSwift6;
  bool canMigrate;
};

// The order is that of Xcode: these come before
// SWIFT_STRICT_CONCURRENCY and the settings that follow it.
const Feature EarlyFeatures[] = {
    {"CONCISE_MAGIC_FILE", "ConciseMagicFile", DEFAULT_SWIFT6, true, false},
    {"FORWARD_TRAILING_CLOSURES", "ForwardTrailingClosures", DEFAULT_SWIFT6,
     true, false},
};

// These come after SWIFT_ENABLE_BARE_SLASH_REGEX.
const Feature Features[] = {
    {"DEPRECATE_APPLICATION_MAIN", "DeprecateApplicationMain",
     DEFAULT_SWIFT6, true, false},
    {"IMPORT_OBJC_FORWARD_DECLS", "ImportObjcForwardDeclarations",
     DEFAULT_SWIFT6, true, false},
    {"DISABLE_OUTWARD_ACTOR_ISOLATION", "DisableOutwardActorInference",
     DEFAULT_SWIFT6_OR_APPROACHABLE, true, false},
    {"ISOLATED_DEFAULT_VALUES", "IsolatedDefaultValues", DEFAULT_SWIFT6, true,
     false},
    {"GLOBAL_CONCURRENCY", "GlobalConcurrency", DEFAULT_SWIFT6, true, false},
    {"INFER_SENDABLE_FROM_CAPTURES", "InferSendableFromCaptures",
     DEFAULT_SWIFT6_OR_APPROACHABLE, true, false},
    {"IMPLICIT_OPEN_EXISTENTIALS", "ImplicitOpenExistentials", DEFAULT_SWIFT6,
     true, false},
    {"REGION_BASED_ISOLATION", "RegionBasedIsolation", DEFAULT_SWIFT6, true,
     false},
    {"DYNAMIC_ACTOR_ISOLATION", "DynamicActorIsolation", DEFAULT_SWIFT6, true,
     false},
    {"NONFROZEN_ENUM_EXHAUSTIVITY", "NonfrozenEnumExhaustivity",
     DEFAULT_SWIFT6, true, false},
    {"GLOBAL_ACTOR_ISOLATED_TYPES_USABILITY",
     "GlobalActorIsolatedTypesUsability", DEFAULT_SWIFT6_OR_APPROACHABLE, true,
     false},
    {"INTERNAL_IMPORTS_BY_DEFAULT", "InternalImportsByDefault", DEFAULT_NO,
     false, false},
    {"MEMBER_IMPORT_VISIBILITY", "MemberImportVisibility", DEFAULT_NO, false,
     true},
    {"EXISTENTIAL_ANY", "ExistentialAny", DEFAULT_NO, false, true},
    {"INFER_ISOLATED_CONFORMANCES", "InferIsolatedConformances",
     DEFAULT_APPROACHABLE, false, true},
    {"NONISOLATED_NONSENDING_BY_DEFAULT", "NonisolatedNonsendingByDefault",
     DEFAULT_APPROACHABLE, false, true},
};

void addFeature(const settings::Table &table, const Feature &feature,
                std::vector<std::string> &out) {
  if (feature.inSwift6 && isSwift6(table))
    return;

  const bool swift6 = table.isYes("SWIFT_UPCOMING_FEATURE_6_0");
  const bool approachable = table.isYes("SWIFT_APPROACHABLE_CONCURRENCY");
  bool byDefault = false;

  switch (feature.byDefault) {
  case DEFAULT_NO:
    break;
  case DEFAULT_SWIFT6:
    byDefault = swift6;
    break;
  case DEFAULT_SWIFT6_OR_APPROACHABLE:
    byDefault = swift6 || approachable;
    break;
  case DEFAULT_APPROACHABLE:
    byDefault = approachable;
    break;
  }

  const std::string setting =
      std::string("SWIFT_UPCOMING_FEATURE_") + feature.setting;
  std::string name = feature.name;

  if (feature.canMigrate && table.get(setting) == "MIGRATE")
    name += ":migrate";
  else if (!isYesOr(table, setting, byDefault))
    return;

  append(out, {"-enable-upcoming-feature", name});
}

std::string getExclusivityFlag(const settings::Table &table) {
  const std::string value = table.get("SWIFT_ENFORCE_EXCLUSIVE_ACCESS");

  if (value == "on")
    return "checked";

  if (value == "off" || value == "compile-time")
    return "unchecked";

  if (value == "none")
    return "none";

  // "full" and "debug-only" check in builds without optimization only.
  if (value == "full" || value == "debug-only")
    return getOptimization(table) == "-Onone" ? "checked" : "unchecked";

  return std::string();
}

std::vector<std::string> getModuleOptions(const settings::Table &table,
                                          bool asLibrary) {
  std::vector<std::string> out;

  if (asLibrary)
    out.push_back("-parse-as-library");

  if (table.isYes("SWIFT_CROSS_MODULE_OPTIMIZATION"))
    out.push_back("-cross-module-optimization");

  const bool wholeSetting = table.isYes("SWIFT_WHOLE_MODULE_OPTIMIZATION");

  if (wholeSetting)
    out.push_back("-whole-module-optimization");

  append(out, {"-module-name", getSwiftModuleName(table)});
  const std::string level = getOptimization(table);

  if (level == "-Owholemodule")
    append(out, {"-O", "-whole-module-optimization"});
  else
    out.push_back(level);

  if (!wholeSetting && level != "-Owholemodule" &&
      table.get("SWIFT_COMPILATION_MODE") == "wholemodule")
    out.push_back("-whole-module-optimization");

  if (table.isYes("SWIFT_DISABLE_SAFETY_CHECKS"))
    out.push_back("-remove-runtime-asserts");

  const std::string exclusivity = getExclusivityFlag(table);

  if (!exclusivity.empty())
    out.push_back("-enforce-exclusivity=" + exclusivity);

  return out;
}

std::vector<std::string> getLanguageOptions(const settings::Table &table) {
  std::vector<std::string> out;

  for (const std::string &condition :
       table.getList("SWIFT_ACTIVE_COMPILATION_CONDITIONS"))
    out.push_back("-D" + condition);

  append(out, table.getList("SWIFT_TOOLCHAIN_FLAGS"));
  append(out, table.getList("OTHER_SWIFT_FLAGS"));

  for (const Feature &feature : EarlyFeatures)
    addFeature(table, feature, out);

  const bool swift6 = isSwift6(table);
  const std::string concurrency = table.get("SWIFT_STRICT_CONCURRENCY");

  if (!swift6 && concurrency == "targeted")
    out.push_back("-strict-concurrency=targeted");
  else if (!swift6 && !concurrency.empty() && concurrency != "minimal")
    append(out, {"-enable-upcoming-feature", "StrictConcurrency"});

  if (table.get("SWIFT_DEFAULT_ACTOR_ISOLATION") == "MainActor")
    out.push_back("-default-isolation=MainActor");

  const std::string memorySafety = table.get("SWIFT_STRICT_MEMORY_SAFETY");

  if (memorySafety == "MIGRATE")
    out.push_back("-strict-memory-safety:migrate");
  else if (table.isYes("SWIFT_STRICT_MEMORY_SAFETY"))
    out.push_back("-strict-memory-safety");

  if (!swift6 && isYesOr(table, "SWIFT_ENABLE_BARE_SLASH_REGEX", true))
    out.push_back("-enable-bare-slash-regex");

  for (const Feature &feature : Features)
    addFeature(table, feature, out);

  if (isYesOr(table, "SWIFT_EXPERIMENTAL_FEATURE_DEBUG_DESCRIPTION_MACRO",
              true))
    append(out,
                 {"-enable-experimental-feature", "DebugDescriptionMacro"});

  return out;
}

std::vector<std::string> getCodegenOptions(const settings::Table &table) {
  std::vector<std::string> out;

  if (isYesOr(table, "GCC_GENERATE_DEBUGGING_SYMBOLS", true)) {
    const std::string format = getOr(table, "SWIFT_DEBUG_INFORMATION_FORMAT",
                                     "DEBUG_INFORMATION_FORMAT");

    if (format == "dwarf" || format == "dwarf-with-dsym")
      out.push_back("-g");

    const std::string version = getOr(
        table, "SWIFT_DEBUG_INFORMATION_VERSION", "DEBUG_INFORMATION_VERSION");

    if (version == "dwarf4" || version == "dwarf5")
      out.push_back("-dwarf-version=" + version.substr(5));
  }

  append(out,
               {"-Xfrontend",
                isYesOr(table, "SWIFT_SERIALIZE_DEBUGGING_OPTIONS", true)
                    ? "-serialize-debugging-options"
                    : "-no-serialize-debugging-options"});

  if (isYesOr(table, "SWIFT_ENABLE_APP_EXTENSION",
              table.isYes("APPLICATION_EXTENSION_API_ONLY")))
    out.push_back("-application-extension");

  if (table.isYes("CLANG_COVERAGE_MAPPING") &&
      isYesOr(table, "ENABLE_CODE_COVERAGE", true))
    append(out, {"-profile-coverage-mapping", "-profile-generate"});

  if (table.isYes("SWIFT_ENABLE_TESTABILITY"))
    out.push_back("-enable-testing");

  if (isYesOr(table, "SWIFT_SUPPRESS_WARNINGS",
              table.isYes("SUPPRESS_WARNINGS")))
    out.push_back("-suppress-warnings");

  if (table.isYes("SWIFT_TREAT_WARNINGS_AS_ERRORS"))
    out.push_back("-warnings-as-errors");

  if (isSwiftLibraryEvolution(table))
    out.push_back("-enable-library-evolution");

  // Xcode gives the importer the hardening of the C++ compiler.
  for (const std::string &arg : getCompilerOptions(table, LANGUAGE_CXX)) {
    if (util::startsWith(arg, "-D_LIBCPP_HARDENING_MODE="))
      append(out, {"-Xcc", arg});
  }

  const std::string version =
      build::getSwiftLanguageVersion(table.get("SWIFT_VERSION"));

  if (!version.empty())
    append(out, {"-swift-version", version});

  return out;
}

bool isParsedAsLibrary(const settings::Table &table,
                       const std::vector<std::string> &sources) {
  return table.isYes("SWIFT_LIBRARIES_ONLY") ||
         (sources.size() == 1 &&
          util::getBaseName(sources[0]) != "main.swift");
}

void addDirectories(const std::string &flag,
                    const std::vector<std::string> &dirs,
                    std::vector<std::string> &seen,
                    std::vector<std::string> &out) {
  for (const std::string &dir : dirs) {
    const std::string key = flag + dir;

    if (std::find(seen.begin(), seen.end(), key) != seen.end())
      continue;

    seen.push_back(key);
    append(out, {flag, dir});
  }
}

// An error for a setting of a feature that the build does not have.
void refuse(const settings::Table &table, const std::string &name,
            std::vector<std::string> &errors) {
  errors.push_back(name + " is '" + table.get(name) +
                   "', which xc-project-build does not support for Swift");
}

} // unnamed namespace

std::vector<std::string> getSwiftSettingErrors(const settings::Table &table) {
  std::vector<std::string> errors;

  if (table.isYes("IS_MACCATALYST"))
    errors.push_back("Swift sources cannot be built for Mac Catalyst yet");

  if (table.get("WRAPPER_EXTENSION") == "framework" &&
      !table.get("SWIFT_OBJC_BRIDGING_HEADER").empty())
    errors.push_back("Using bridging headers with framework targets is "
                     "unsupported");

  const std::string version = table.get("SWIFT_VERSION");

  if (build::getSwiftLanguageVersion(version).empty())
    errors.push_back("SWIFT_VERSION '" + version +
                     "' is unsupported, supported versions are: 4.0, 4.2, "
                     "5.0, 6.0.");

  if (!isYesByDefault(table, "SWIFT_ALLOW_INSTALL_OBJC_HEADER") &&
      installsSwiftHeader(table))
    errors.push_back("SWIFT_ALLOW_INSTALL_OBJC_HEADER is not allowed in the "
                     "current context");

  if (table.get("SWIFT_OBJC_INTEROP_MODE") == "objcxx")
    refuse(table, "SWIFT_OBJC_INTEROP_MODE", errors);

  // The setting for Swift follows the one for all languages.
  const char *const sanitizers[][2] = {
      {"SWIFT_ADDRESS_SANITIZER", "ENABLE_ADDRESS_SANITIZER"},
      {"SWIFT_THREAD_SANITIZER", "ENABLE_THREAD_SANITIZER"},
      {"SWIFT_SCUDO_SANITIZER", "ENABLE_SCUDO_SANITIZER"},
      {"SWIFT_MEMORY_TAGGING_ADDRESS_SANITIZER",
       "ENABLE_MEMORY_TAGGING_ADDRESS_SANITIZER"},
  };

  for (const auto &names : sanitizers) {
    const char *name = table.isDefined(names[0]) ? names[0] : names[1];

    if (table.isYes(name))
      refuse(table, name, errors);
  }

  const std::string lto = table.get("SWIFT_LTO");

  if (!lto.empty() && lto != "NO")
    refuse(table, "SWIFT_LTO", errors);

  const std::string reflection = table.get("SWIFT_REFLECTION_METADATA_LEVEL");

  if (!reflection.empty() && reflection != "all")
    refuse(table, "SWIFT_REFLECTION_METADATA_LEVEL", errors);

  for (const char *name : {"SWIFT_PACKAGE_NAME", "SWIFT_MODULE_ALIASES",
                           "SWIFT_LOAD_BINARY_MACROS"}) {
    if (!table.get(name).empty())
      refuse(table, name, errors);
  }

  // Macros of their own and C++ interoperability through other flags.
  for (const std::string &arg : table.getList("OTHER_SWIFT_FLAGS")) {
    if (util::startsWith(arg, "-load-plugin-") ||
        arg == "-external-plugin-path" || arg == "-plugin-path" ||
        util::startsWith(arg, "-cxx-interoperability-mode") ||
        arg == "-enable-experimental-cxx-interop") {
      errors.push_back("OTHER_SWIFT_FLAGS has '" + arg +
                       "', which xc-project-build does not support for Swift");
    }
  }

  return errors;
}

std::vector<std::string>
getIgnoredSwiftSettings(const settings::Table &table) {
  std::vector<std::string> names;

  for (const char *name :
       {"SWIFT_WARNINGS_AS_ERRORS_GROUPS", "SWIFT_WARNINGS_AS_WARNINGS_GROUPS",
        "SWIFT_SKIP_AUTOLINKING_FRAMEWORKS",
        "SWIFT_SKIP_AUTOLINKING_LIBRARIES"}) {
    if (!table.get(name).empty())
      names.push_back(name);
  }

  for (const char *name :
       {"SWIFT_SKIP_AUTOLINKING_ALL_FRAMEWORKS",
        "SWIFT_ENABLE_OPAQUE_TYPE_ERASURE", "SWIFT_ENABLE_EMBEDDED",
        "SWIFT_ENABLE_PREFIX_MAPPING"}) {
    if (table.isYes(name))
      names.push_back(name);
  }

  // This one defaults to the setting of all languages.
  if (isYesOr(table, "SWIFT_LIBFUZZER", table.isYes("ENABLE_LIBFUZZER")))
    names.push_back("SWIFT_LIBFUZZER");

  if (!isYesOr(table, "SWIFT_MODULES_AUTOLINK", true))
    names.push_back("SWIFT_MODULES_AUTOLINK");

  // Anything but YES and NO leaves it to the compiler.
  const std::string framePointers = table.get("SWIFT_OMIT_FRAME_POINTERS");

  if (framePointers == "YES" || framePointers == "NO")
    names.push_back("SWIFT_OMIT_FRAME_POINTERS");

  return names;
}

bool isSwiftLibraryEvolution(const settings::Table &table) {
  return isYesOr(table, "SWIFT_ENABLE_LIBRARY_EVOLUTION",
                 table.isYes("BUILD_LIBRARY_FOR_DISTRIBUTION"));
}

bool emitsSwiftInterface(const settings::Table &table) {
  return isYesOr(table, "SWIFT_EMIT_MODULE_INTERFACE",
                 table.isYes("BUILD_LIBRARY_FOR_DISTRIBUTION"));
}

std::string getSwiftModuleName(const settings::Table &table) {
  return getOr(table, "SWIFT_MODULE_NAME", "PRODUCT_MODULE_NAME");
}

std::string getSwiftHeaderName(const settings::Table &table) {
  return table.isDefined("SWIFT_OBJC_INTERFACE_HEADER_NAME")
             ? table.get("SWIFT_OBJC_INTERFACE_HEADER_NAME")
             : getSwiftModuleName(table) + "-Swift.h";
}

bool installsSwiftHeader(const settings::Table &table) {
  return table.get("WRAPPER_EXTENSION") == "framework" &&
         !getSwiftHeaderName(table).empty() &&
         isYesByDefault(table, "SWIFT_INSTALL_MODULE") &&
         isYesByDefault(table, "SWIFT_INSTALL_OBJC_HEADER");
}

bool isSwiftWholeModule(const settings::Table &table) {
  return table.isYes("SWIFT_WHOLE_MODULE_OPTIMIZATION") ||
         getOptimization(table) == "-Owholemodule" ||
         table.get("SWIFT_COMPILATION_MODE") == "wholemodule";
}

SwiftOptions getSwiftOptions(const settings::Table &table,
                             const std::vector<std::string> &sources) {
  SwiftOptions options;
  options.module = getModuleOptions(table, isParsedAsLibrary(table, sources));
  options.language = getLanguageOptions(table);
  options.codegen = getCodegenOptions(table);
  return options;
}

std::vector<std::string> getSwiftSearchPaths(const settings::Table &table) {
  std::vector<std::string> out;
  std::vector<std::string> seen;
  const std::vector<std::string> products = {table.get("BUILT_PRODUCTS_DIR")};
  addDirectories("-I", products, seen, out);
  addDirectories("-I", getSearchPaths(table, "SWIFT_INCLUDE_PATHS"), seen,
                 out);
  addDirectories("-Isystem",
                 getSearchPaths(table, "SWIFT_SYSTEM_INCLUDE_PATHS"), seen,
                 out);
  // FRAMEWORK_SEARCH_PATHS starts with the products; without the default
  // header search paths they come here.
  addDirectories("-F", products, seen, out);

  for (const char *name :
       {"FRAMEWORK_SEARCH_PATHS", "SYSTEM_FRAMEWORK_SEARCH_PATHS"})
    addDirectories("-F", getSearchPaths(table, name), seen, out);

  return out;
}

std::vector<std::string>
getSwiftClangOptions(const settings::Table &table,
                     const std::vector<std::string> &headerArguments) {
  std::vector<std::string> out;

  for (const std::string &arg : headerArguments)
    append(out, {"-Xcc", arg});

  for (const std::string &definition :
       table.getList("GCC_PREPROCESSOR_DEFINITIONS"))
    append(out, {"-Xcc", "-D" + definition});

  return out;
}

} // namespace plan
