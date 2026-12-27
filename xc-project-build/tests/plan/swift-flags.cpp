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


// The arguments of swiftc of src/plan/swift-flags.cpp. The expected
// arguments are those of the commands of swiftc in the build logs of Xcode
// 27.3 for generated projects, and its Swift specification.

#include <string>
#include <vector>

#include "plan/swift-flags.h"
#include "settings/table.h"
#include "test-framework/test.h"

namespace {

std::string join(const std::vector<std::string> &items) {
  std::string text;

  for (const std::string &item : items)
    text += (text.empty() ? "" : " ") + item;

  return text;
}

// The settings of a Debug build of a tool.
settings::Table makeTable() {
  settings::Table table;
  table.push("SRCROOT", "/src");
  table.push("BUILT_PRODUCTS_DIR", "/src/build/Debug");
  table.push("PRODUCT_MODULE_NAME", "tool");
  table.push("SWIFT_VERSION", "5.0");
  table.push("SWIFT_OPTIMIZATION_LEVEL", "-Onone");
  table.push("SWIFT_ACTIVE_COMPILATION_CONDITIONS", "DEBUG");
  table.push("SWIFT_ENABLE_TESTABILITY", "YES");
  table.push("DEBUG_INFORMATION_FORMAT", "dwarf");
  table.push("GCC_OPTIMIZATION_LEVEL", "0");
  return table;
}

// The three parts, the first two separated by " | ".
std::string getArguments(const settings::Table &table,
                         const std::vector<std::string> &sources = {
                             "/src/main.swift", "/src/a.swift"}) {
  const plan::SwiftOptions options = plan::getSwiftOptions(table, sources);
  return join(options.module) + " | " + join(options.language) + " | " +
         join(options.codegen);
}

struct Case {
  const char *name;
  std::vector<std::pair<const char *, const char *>> settings;
};

settings::Table makeTable(const Case &row) {
  settings::Table table = makeTable();

  for (const auto &setting : row.settings)
    table.push(setting.first, setting.second);

  return table;
}

} // unnamed namespace

TEST("the arguments of a Debug build") {
  CHECK_EQ(getArguments(makeTable()),
           "-module-name tool -Onone | -DDEBUG -enable-bare-slash-regex "
           "-enable-experimental-feature DebugDescriptionMacro | -g "
           "-Xfrontend -serialize-debugging-options -enable-testing -Xcc "
           "-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG "
           "-swift-version 5");
}

TEST("the arguments of a Release build in whole module mode") {
  settings::Table table = makeTable();
  table.push("SWIFT_OPTIMIZATION_LEVEL", "");
  table.push("SWIFT_COMPILATION_MODE", "wholemodule");
  table.push("SWIFT_ACTIVE_COMPILATION_CONDITIONS", "");
  table.push("SWIFT_ENABLE_TESTABILITY", "NO");
  table.push("DEBUG_INFORMATION_FORMAT", "dwarf-with-dsym");
  table.push("GCC_OPTIMIZATION_LEVEL", "s");
  CHECK_EQ(getArguments(table),
           "-module-name tool -O -whole-module-optimization | "
           "-enable-bare-slash-regex -enable-experimental-feature "
           "DebugDescriptionMacro | -g -Xfrontend "
           "-serialize-debugging-options -swift-version 5");
  CHECK(plan::isSwiftWholeModule(table));
  CHECK(!plan::isSwiftWholeModule(makeTable()));
}

TEST("the optimization and the module options") {
  struct Row {
    Case settings;
    const char *module;
  };

  for (const Row &row :
       {Row{{"level", {{"SWIFT_OPTIMIZATION_LEVEL", "-Osize"}}},
            "-module-name tool -Osize"},
        Row{{"Owholemodule",
             {{"SWIFT_OPTIMIZATION_LEVEL", "-Owholemodule"},
              {"SWIFT_COMPILATION_MODE", "wholemodule"}}},
            "-module-name tool -O -whole-module-optimization"},
        Row{{"setting and library",
             {{"SWIFT_WHOLE_MODULE_OPTIMIZATION", "YES"},
              {"SWIFT_LIBRARIES_ONLY", "YES"},
              {"SWIFT_MODULE_NAME", "Other"}}},
            "-parse-as-library -whole-module-optimization -module-name Other "
            "-Onone"},
        Row{{"checks",
             {{"SWIFT_DISABLE_SAFETY_CHECKS", "YES"},
              {"SWIFT_ENFORCE_EXCLUSIVE_ACCESS", "on"}}},
            "-module-name tool -Onone -remove-runtime-asserts "
            "-enforce-exclusivity=checked"},
        Row{{"full in Debug", {{"SWIFT_ENFORCE_EXCLUSIVE_ACCESS", "full"}}},
            "-module-name tool -Onone -enforce-exclusivity=checked"},
        Row{{"debug-only in Release",
             {{"SWIFT_ENFORCE_EXCLUSIVE_ACCESS", "debug-only"},
              {"SWIFT_OPTIMIZATION_LEVEL", "-O"}}},
            "-module-name tool -O -enforce-exclusivity=unchecked"},
        Row{{"off", {{"SWIFT_ENFORCE_EXCLUSIVE_ACCESS", "off"}}},
            "-module-name tool -Onone -enforce-exclusivity=unchecked"},
        Row{{"cross module", {{"SWIFT_CROSS_MODULE_OPTIMIZATION", "YES"}}},
            "-cross-module-optimization -module-name tool -Onone"}}) {
    ut::Context context(row.settings.name);
    CHECK_EQ(join(plan::getSwiftOptions(makeTable(row.settings),
                                        {"/src/main.swift", "/src/a.swift"})
                      .module),
             row.module);
  }
}

TEST("-parse-as-library for a single file that is not main.swift") {
  const settings::Table table = makeTable();
  const auto module = [&table](const std::vector<std::string> &sources) {
    return join(plan::getSwiftOptions(table, sources).module);
  };
  CHECK_EQ(module({"/src/a.swift"}),
           "-parse-as-library -module-name tool -Onone");
  CHECK_EQ(module({"/src/main.swift"}), "-module-name tool -Onone");
  CHECK_EQ(module({"/src/a.swift", "/src/b.swift"}),
           "-module-name tool -Onone");
}

TEST("conditions, flags and language features") {
  struct Row {
    Case settings;
    const char *language; // without the DebugDescriptionMacro flag
  };

  for (const Row &row :
       {Row{{"flags",
             {{"SWIFT_ACTIVE_COMPILATION_CONDITIONS", "AA BB"},
              {"SWIFT_TOOLCHAIN_FLAGS", "-DT"},
              {"OTHER_SWIFT_FLAGS", "-DO -warn-concurrency"},
              {"SWIFT_STRICT_CONCURRENCY", "complete"},
              {"SWIFT_UPCOMING_FEATURE_EXISTENTIAL_ANY", "YES"},
              {"SWIFT_DEFAULT_ACTOR_ISOLATION", "MainActor"},
              {"SWIFT_STRICT_MEMORY_SAFETY", "YES"}}},
            "-DAA -DBB -DT -DO -warn-concurrency -enable-upcoming-feature "
            "StrictConcurrency -default-isolation=MainActor "
            "-strict-memory-safety -enable-bare-slash-regex "
            "-enable-upcoming-feature ExistentialAny"},
        Row{{"targeted",
             {{"SWIFT_STRICT_CONCURRENCY", "targeted"},
              {"SWIFT_STRICT_MEMORY_SAFETY", "MIGRATE"},
              {"SWIFT_ENABLE_BARE_SLASH_REGEX", "NO"}}},
            "-DDEBUG -strict-concurrency=targeted "
            "-strict-memory-safety:migrate"},
        Row{{"approachable concurrency",
             {{"SWIFT_APPROACHABLE_CONCURRENCY", "YES"}}},
            "-DDEBUG -enable-bare-slash-regex -enable-upcoming-feature "
            "DisableOutwardActorInference -enable-upcoming-feature "
            "InferSendableFromCaptures -enable-upcoming-feature "
            "GlobalActorIsolatedTypesUsability -enable-upcoming-feature "
            "InferIsolatedConformances -enable-upcoming-feature "
            "NonisolatedNonsendingByDefault"},
        Row{{"approachable concurrency with overrides",
             {{"SWIFT_APPROACHABLE_CONCURRENCY", "YES"},
              {"SWIFT_UPCOMING_FEATURE_INFER_SENDABLE_FROM_CAPTURES", "NO"},
              {"SWIFT_UPCOMING_FEATURE_INFER_ISOLATED_CONFORMANCES",
               "MIGRATE"}}},
            "-DDEBUG -enable-bare-slash-regex -enable-upcoming-feature "
            "DisableOutwardActorInference -enable-upcoming-feature "
            "GlobalActorIsolatedTypesUsability -enable-upcoming-feature "
            "InferIsolatedConformances:migrate -enable-upcoming-feature "
            "NonisolatedNonsendingByDefault"},
        // Swift 6 has most features and complete concurrency checking; no
        // flag for them.
        Row{{"Swift 6",
             {{"SWIFT_VERSION", "6.0"},
              {"SWIFT_STRICT_CONCURRENCY", "complete"},
              {"SWIFT_UPCOMING_FEATURE_CONCISE_MAGIC_FILE", "YES"},
              {"SWIFT_APPROACHABLE_CONCURRENCY", "YES"},
              {"SWIFT_UPCOMING_FEATURE_INTERNAL_IMPORTS_BY_DEFAULT", "YES"},
              {"SWIFT_UPCOMING_FEATURE_MEMBER_IMPORT_VISIBILITY",
               "MIGRATE"}}},
            "-DDEBUG -enable-upcoming-feature InternalImportsByDefault "
            "-enable-upcoming-feature MemberImportVisibility:migrate "
            "-enable-upcoming-feature InferIsolatedConformances "
            "-enable-upcoming-feature NonisolatedNonsendingByDefault"},
        Row{{"the features of Swift 6 in Swift 5",
             {{"SWIFT_UPCOMING_FEATURE_6_0", "YES"}}},
            "-DDEBUG -enable-upcoming-feature ConciseMagicFile "
            "-enable-upcoming-feature ForwardTrailingClosures "
            "-enable-bare-slash-regex -enable-upcoming-feature "
            "DeprecateApplicationMain -enable-upcoming-feature "
            "ImportObjcForwardDeclarations -enable-upcoming-feature "
            "DisableOutwardActorInference -enable-upcoming-feature "
            "IsolatedDefaultValues -enable-upcoming-feature "
            "GlobalConcurrency -enable-upcoming-feature "
            "InferSendableFromCaptures -enable-upcoming-feature "
            "ImplicitOpenExistentials -enable-upcoming-feature "
            "RegionBasedIsolation -enable-upcoming-feature "
            "DynamicActorIsolation -enable-upcoming-feature "
            "NonfrozenEnumExhaustivity -enable-upcoming-feature "
            "GlobalActorIsolatedTypesUsability"}}) {
    ut::Context context(row.settings.name);
    CHECK_EQ(join(plan::getSwiftOptions(makeTable(row.settings), {})
                      .language),
             std::string(row.language) +
                 " -enable-experimental-feature DebugDescriptionMacro");
  }
}

TEST("the options of the code generation") {
  const Case row = {"all",
                    {{"DEBUG_INFORMATION_FORMAT", "dwarf-with-dsym"},
                     {"SWIFT_SERIALIZE_DEBUGGING_OPTIONS", "NO"},
                     {"APPLICATION_EXTENSION_API_ONLY", "YES"},
                     {"CLANG_COVERAGE_MAPPING", "YES"},
                     {"SWIFT_SUPPRESS_WARNINGS", "YES"},
                     {"SWIFT_TREAT_WARNINGS_AS_ERRORS", "YES"},
                     {"GCC_OPTIMIZATION_LEVEL", "s"},
                     {"SWIFT_VERSION", "4.2"}}};
  CHECK_EQ(join(plan::getSwiftOptions(makeTable(row), {}).codegen),
           "-g -Xfrontend -no-serialize-debugging-options "
           "-application-extension -profile-coverage-mapping "
           "-profile-generate -enable-testing -suppress-warnings "
           "-warnings-as-errors -swift-version 4.2");
  settings::Table table = makeTable();
  table.push("GCC_GENERATE_DEBUGGING_SYMBOLS", "NO");
  CHECK_NOT_CONTAINS(join(plan::getSwiftOptions(table, {}).codegen), "-g ");
}

TEST("the search paths of swiftc") {
  settings::Table table = makeTable();
  table.push("SWIFT_INCLUDE_PATHS", "/src/build/Debug /src/Inc Lib");
  table.push("SWIFT_SYSTEM_INCLUDE_PATHS", "/src/SysInc");
  table.push("FRAMEWORK_SEARCH_PATHS", "/src/build/Debug /src/Vendor Lib");
  table.push("SYSTEM_FRAMEWORK_SEARCH_PATHS", "/src/Sys");
  CHECK_EQ(join(plan::getSwiftSearchPaths(table)),
           "-I /src/build/Debug -I /src/Inc -I Lib -Isystem /src/SysInc "
           "-F /src/build/Debug -F /src/Vendor -F Lib -F /src/Sys");
}

TEST("the arguments of the Clang importer") {
  settings::Table table = makeTable();
  table.push("GCC_PREPROCESSOR_DEFINITIONS", "FOO=1 BAR");
  CHECK_EQ(join(plan::getSwiftClangOptions(table, {"-iquote", "/a.hmap"})),
           "-Xcc -iquote -Xcc /a.hmap -Xcc -DFOO=1 -Xcc -DBAR");
}

TEST("the names of the module and of the header") {
  settings::Table table = makeTable();
  CHECK_EQ(plan::getSwiftModuleName(table), "tool");
  CHECK_EQ(plan::getSwiftHeaderName(table), "tool-Swift.h");
  table.push("SWIFT_MODULE_NAME", "Other");
  CHECK_EQ(plan::getSwiftHeaderName(table), "Other-Swift.h");
  table.push("SWIFT_OBJC_INTERFACE_HEADER_NAME", "H.h");
  CHECK_EQ(plan::getSwiftHeaderName(table), "H.h");
}

TEST("library evolution and module interfaces") {
  struct Row {
    Case settings;
    bool evolution;
    bool interface;
  };

  // Measured with Xcode 27.3.
  for (const Row &row :
       {Row{{"none", {}}, false, false},
        Row{{"distribution", {{"BUILD_LIBRARY_FOR_DISTRIBUTION", "YES"}}},
            true, true},
        Row{{"evolution", {{"SWIFT_ENABLE_LIBRARY_EVOLUTION", "YES"}}}, true,
            false},
        Row{{"interface", {{"SWIFT_EMIT_MODULE_INTERFACE", "YES"}}}, false,
            true},
        Row{{"no evolution",
             {{"BUILD_LIBRARY_FOR_DISTRIBUTION", "YES"},
              {"SWIFT_ENABLE_LIBRARY_EVOLUTION", "NO"}}},
            false, true},
        Row{{"no interface",
             {{"BUILD_LIBRARY_FOR_DISTRIBUTION", "YES"},
              {"SWIFT_EMIT_MODULE_INTERFACE", "NO"}}},
            true, false}}) {
    ut::Context context(row.settings.name);
    const settings::Table table = makeTable(row.settings);
    CHECK_EQ(plan::isSwiftLibraryEvolution(table), row.evolution);
    CHECK_EQ(plan::emitsSwiftInterface(table), row.interface);
    CHECK_EQ(join(plan::getSwiftOptions(table, {}).codegen)
                     .find("-enable-library-evolution") != std::string::npos,
             row.evolution);
  }
}

TEST("settings that stop the build of Swift sources") {
  struct Row {
    Case settings;
    const char *error; // empty for none
  };

  for (const Row &row :
       {Row{{"none", {}}, ""},
        Row{{"no version", {{"SWIFT_VERSION", ""}}},
            "SWIFT_VERSION '' is unsupported, supported versions are: 4.0, "
            "4.2, 5.0, 6.0."},
        Row{{"version 7", {{"SWIFT_VERSION", "7"}}},
            "SWIFT_VERSION '7' is unsupported, supported versions are: 4.0, "
            "4.2, 5.0, 6.0."},
        Row{{"Catalyst", {{"IS_MACCATALYST", "YES"}}},
            "Swift sources cannot be built for Mac Catalyst yet"},
        // Measured with Xcode 27.3.
        Row{{"header of a framework",
             {{"SWIFT_ALLOW_INSTALL_OBJC_HEADER", "NO"},
              {"WRAPPER_EXTENSION", "framework"}}},
            "SWIFT_ALLOW_INSTALL_OBJC_HEADER is not allowed in the current "
            "context"},
        Row{{"header of a tool",
             {{"SWIFT_ALLOW_INSTALL_OBJC_HEADER", "NO"}}},
            ""},
        Row{{"bridging header of a framework",
             {{"SWIFT_OBJC_BRIDGING_HEADER", "b.h"},
              {"WRAPPER_EXTENSION", "framework"}}},
            "Using bridging headers with framework targets is unsupported"},
        Row{{"bridging header", {{"SWIFT_OBJC_BRIDGING_HEADER", "b.h"}}}, ""},
        Row{{"distribution", {{"BUILD_LIBRARY_FOR_DISTRIBUTION", "YES"}}},
            ""},
        Row{{"C++", {{"SWIFT_OBJC_INTEROP_MODE", "objcxx"}}},
            "SWIFT_OBJC_INTEROP_MODE is 'objcxx'"},
        Row{{"C++ flag",
             {{"OTHER_SWIFT_FLAGS", "-cxx-interoperability-mode=default"}}},
            "OTHER_SWIFT_FLAGS has '-cxx-interoperability-mode=default'"},
        Row{{"macros", {{"OTHER_SWIFT_FLAGS", "-load-plugin-executable x"}}},
            "OTHER_SWIFT_FLAGS has '-load-plugin-executable'"},
        Row{{"binary macros", {{"SWIFT_LOAD_BINARY_MACROS", "/m"}}},
            "SWIFT_LOAD_BINARY_MACROS is '/m'"},
        Row{{"address sanitizer", {{"ENABLE_ADDRESS_SANITIZER", "YES"}}},
            "ENABLE_ADDRESS_SANITIZER is 'YES'"},
        Row{{"thread sanitizer", {{"SWIFT_THREAD_SANITIZER", "YES"}}},
            "SWIFT_THREAD_SANITIZER is 'YES'"},
        Row{{"sanitizer off for Swift",
             {{"ENABLE_ADDRESS_SANITIZER", "YES"},
              {"SWIFT_ADDRESS_SANITIZER", "NO"}}},
            ""},
        Row{{"LTO", {{"SWIFT_LTO", "YES_THIN"}}}, "SWIFT_LTO is 'YES_THIN'"},
        Row{{"reflection", {{"SWIFT_REFLECTION_METADATA_LEVEL", "none"}}},
            "SWIFT_REFLECTION_METADATA_LEVEL is 'none'"},
        Row{{"package", {{"SWIFT_PACKAGE_NAME", "p"}}},
            "SWIFT_PACKAGE_NAME is 'p'"},
        Row{{"aliases", {{"SWIFT_MODULE_ALIASES", "A=B"}}},
            "SWIFT_MODULE_ALIASES is 'A=B'"}}) {
    ut::Context context(row.settings.name);
    const std::vector<std::string> errors =
        plan::getSwiftSettingErrors(makeTable(row.settings));

    if (std::string(row.error).empty()) {
      CHECK_EQ(join(errors), "");
    } else {
      REQUIRE(errors.size() == 1);
      CHECK_CONTAINS(errors[0], row.error);
    }
  }
}

TEST("settings of swiftc that are left out") {
  settings::Table table = makeTable();
  CHECK_EQ(join(plan::getIgnoredSwiftSettings(table)), "");

  // The values without an effect on the command.
  for (const Case &row :
       {Case{"defaults",
             {{"SWIFT_MODULES_AUTOLINK", "YES"},
              {"SWIFT_OMIT_FRAME_POINTERS", "compiler-default"},
              {"SWIFT_ENABLE_EMBEDDED", "NO"}}},
        Case{"off for Swift",
             {{"ENABLE_LIBFUZZER", "YES"}, {"SWIFT_LIBFUZZER", "NO"}}}}) {
    ut::Context context(row.name);
    CHECK_EQ(join(plan::getIgnoredSwiftSettings(makeTable(row))), "");
  }

  const Case all{"all",
                 {{"SWIFT_WARNINGS_AS_ERRORS_GROUPS", "g"},
                  {"SWIFT_WARNINGS_AS_WARNINGS_GROUPS", "g"},
                  {"SWIFT_SKIP_AUTOLINKING_FRAMEWORKS", "F"},
                  {"SWIFT_SKIP_AUTOLINKING_LIBRARIES", "l"},
                  {"SWIFT_SKIP_AUTOLINKING_ALL_FRAMEWORKS", "YES"},
                  {"SWIFT_ENABLE_OPAQUE_TYPE_ERASURE", "YES"},
                  {"SWIFT_ENABLE_EMBEDDED", "YES"},
                  {"SWIFT_ENABLE_PREFIX_MAPPING", "YES"},
                  {"ENABLE_LIBFUZZER", "YES"},
                  {"SWIFT_MODULES_AUTOLINK", "NO"},
                  {"SWIFT_OMIT_FRAME_POINTERS", "NO"}}};
  CHECK_EQ(join(plan::getIgnoredSwiftSettings(makeTable(all))),
           "SWIFT_WARNINGS_AS_ERRORS_GROUPS SWIFT_WARNINGS_AS_WARNINGS_GROUPS "
           "SWIFT_SKIP_AUTOLINKING_FRAMEWORKS SWIFT_SKIP_AUTOLINKING_LIBRARIES "
           "SWIFT_SKIP_AUTOLINKING_ALL_FRAMEWORKS "
           "SWIFT_ENABLE_OPAQUE_TYPE_ERASURE SWIFT_ENABLE_EMBEDDED "
           "SWIFT_ENABLE_PREFIX_MAPPING SWIFT_LIBFUZZER SWIFT_MODULES_AUTOLINK "
           "SWIFT_OMIT_FRAME_POINTERS");
}
