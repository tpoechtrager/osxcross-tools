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



// The compiler and linker arguments of src/plan/flags.cpp. The expected
// arguments are those of the build logs of Apple's xcodebuild 26.6, of
// projects of the oracle and of generated projects (see tests/README.md).

#include <string>
#include <vector>

#include "plan/flags.h"
#include "settings/table.h"
#include "test-framework/test.h"

namespace {

std::string join(const std::vector<std::string> &items) {
  std::string text;

  for (const std::string &item : items)
    text += (text.empty() ? "" : " ") + item;

  return text;
}

std::string getArguments(const settings::Table &table,
                         plan::Language language) {
  return join(
      plan::sortCompilerArguments(plan::getCompilerOptions(table, language)));
}

// The settings of a Debug build of a tool with modules.
settings::Table makeTable() {
  settings::Table table;
  table.push("SDKROOT", "/sdk");
  table.push("CLANG_ENABLE_MODULES", "YES");
  table.push("GCC_C_LANGUAGE_STANDARD", "gnu11");
  table.push("GCC_OPTIMIZATION_LEVEL", "0");
  table.push("GCC_PREPROCESSOR_DEFINITIONS", "DEBUG=1 ");
  table.push("DEBUG_INFORMATION_FORMAT", "dwarf");
  table.push("GCC_SYMBOLS_PRIVATE_EXTERN", "YES");
  table.push("CURRENT_ARCH", "x86_64");
  // The default for x86_64 (src/build/defaults.cpp).
  table.push("GCC_WARN_64_TO_32_BIT_CONVERSION", "YES");
  return table;
}

} // unnamed namespace

TEST("the arguments of a C file") {
  settings::Table table = makeTable();
  CHECK_EQ(getArguments(table, plan::LANGUAGE_C),
           "-fmessage-length=0 -fdiagnostics-show-note-include-stack "
           "-fmacro-backtrace-limit=0 -fno-color-diagnostics "
           "-Wnon-modular-include-in-framework-module "
           "-Werror=non-modular-include-in-framework-module -Wno-trigraphs "
           "-Wno-missing-field-initializers -Wno-missing-prototypes "
           "-Wno-return-type -Wno-missing-braces -Wparentheses -Wswitch "
           "-Wno-unused-function -Wno-unused-label -Wno-unused-parameter "
           "-Wno-unused-variable -Wunused-value -Wno-empty-body "
           "-Wno-uninitialized -Wno-unknown-pragmas -Wno-shadow "
           "-Wno-four-char-constants -Wno-conversion "
           "-Wno-constant-conversion -Wno-int-conversion "
           "-Wno-bool-conversion -Wno-enum-conversion -Wno-float-conversion "
           "-Wno-non-literal-null-conversion -Wno-objc-literal-conversion "
           "-Wshorten-64-to-32 -Wpointer-sign -Wno-newline-eof "
           "-Wno-implicit-fallthrough -isysroot /sdk "
           "-fstrict-aliasing -Wdeprecated-declarations -Wno-sign-conversion "
           "-Wno-infinite-recursion -Wno-comma "
           "-Wno-block-capture-autoreleasing -Wno-strict-prototypes "
           "-Wno-semicolon-before-method-body "
           "-std=gnu11 -fmodules -gmodules -fpascal-strings -O0 -DDEBUG=1 "
           "-fasm-blocks -g -fvisibility=hidden");

  // Only x86 has -fasm-blocks; a static library has no -gmodules and,
  // like a dynamic library, no -fvisibility=hidden.
  table.push("CURRENT_ARCH", "arm64");
  table.push("CLANG_ENABLE_MODULE_DEBUGGING", "NO");
  table.push("GCC_SYMBOLS_PRIVATE_EXTERN", "NO");
  CHECK_CONTAINS(getArguments(table, plan::LANGUAGE_C),
                 "-Wno-semicolon-before-method-body -std=gnu11 -fmodules "
                 "-fpascal-strings -O0 -DDEBUG=1 -g");
}

TEST("the arguments of a C++ file") {
  settings::Table table = makeTable();
  table.push("CLANG_CXX_LANGUAGE_STANDARD", "gnu++17");
  table.push("CLANG_CXX_LIBRARY", "libc++");
  table.push("GCC_INLINES_ARE_PRIVATE_EXTERN", "YES");
  CHECK_EQ(getArguments(table, plan::LANGUAGE_CXX),
           "-fmessage-length=0 -fdiagnostics-show-note-include-stack "
           "-fmacro-backtrace-limit=0 -fno-color-diagnostics "
           "-Wnon-modular-include-in-framework-module "
           "-Werror=non-modular-include-in-framework-module -Wno-trigraphs "
           "-Wno-missing-field-initializers -Wno-missing-prototypes "
           "-Wno-return-type -Wno-non-virtual-dtor -Wno-overloaded-virtual "
           "-Wno-exit-time-destructors -Wno-missing-braces -Wparentheses "
           "-Wswitch -Wno-unused-function -Wno-unused-label "
           "-Wno-unused-parameter -Wno-unused-variable -Wunused-value "
           "-Wno-empty-body -Wno-uninitialized -Wno-unknown-pragmas "
           "-Wno-shadow -Wno-four-char-constants -Wno-conversion "
           "-Wno-constant-conversion -Wno-int-conversion "
           "-Wno-bool-conversion -Wno-enum-conversion -Wno-float-conversion "
           "-Wno-non-literal-null-conversion -Wno-objc-literal-conversion "
           "-Wshorten-64-to-32 -Wno-newline-eof -Wno-c++11-extensions "
           "-Wno-implicit-fallthrough -isysroot /sdk "
           "-fstrict-aliasing -Wdeprecated-declarations -Winvalid-offsetof "
           "-Wno-sign-conversion -Wno-infinite-recursion -Wno-move "
           "-Wno-comma -Wno-block-capture-autoreleasing "
           "-Wno-strict-prototypes -Wno-range-loop-analysis "
           "-Wno-semicolon-before-method-body "
           "-std=gnu++17 -stdlib=libc++ -fmodules -fno-cxx-modules "
           "-gmodules "
           "-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG "
           "-fpascal-strings -O0 -DDEBUG=1 -fasm-blocks -g "
           "-fvisibility=hidden -fvisibility-inlines-hidden");
}

TEST("the arguments of an Objective-C file of a framework") {
  settings::Table table = makeTable();
  table.push("CLANG_ENABLE_OBJC_ARC", "YES");
  table.push("DEFINES_MODULE", "YES");
  table.push("PRODUCT_MODULE_NAME", "MyFW");
  table.push("GCC_SYMBOLS_PRIVATE_EXTERN", "NO");
  CHECK_EQ(getArguments(table, plan::LANGUAGE_OBJC),
           "-fmessage-length=0 -fdiagnostics-show-note-include-stack "
           "-fmacro-backtrace-limit=0 -fno-color-diagnostics "
           "-Wnon-modular-include-in-framework-module "
           "-Werror=non-modular-include-in-framework-module -Wno-trigraphs "
           "-Wno-missing-field-initializers -Wno-missing-prototypes "
           "-Wno-return-type -Wno-implicit-atomic-properties "
           "-Wno-objc-interface-ivars -Wno-arc-repeated-use-of-weak "
           "-Wno-missing-braces -Wparentheses -Wswitch "
           "-Wno-unused-function -Wno-unused-label -Wno-unused-parameter "
           "-Wno-unused-variable -Wunused-value -Wno-empty-body "
           "-Wno-uninitialized -Wno-unknown-pragmas -Wno-shadow "
           "-Wno-four-char-constants -Wno-conversion "
           "-Wno-constant-conversion -Wno-int-conversion "
           "-Wno-bool-conversion -Wno-enum-conversion -Wno-float-conversion "
           "-Wno-non-literal-null-conversion -Wno-objc-literal-conversion "
           "-Wshorten-64-to-32 -Wpointer-sign -Wno-newline-eof "
           "-Wno-selector -Wno-strict-selector-match "
           "-Wno-undeclared-selector -Wno-deprecated-implementations "
           "-Wno-implicit-fallthrough -isysroot /sdk "
           "-fstrict-aliasing -Wprotocol -Wdeprecated-declarations "
           "-Wno-sign-conversion -Wno-infinite-recursion -Wno-comma "
           "-Wno-block-capture-autoreleasing -Wno-strict-prototypes "
           "-Wno-semicolon-before-method-body "
           "-std=gnu11 -fobjc-arc -fmodules -gmodules -fmodule-name=MyFW "
           "-fpascal-strings -O0 -DDEBUG=1 "
           "-DOBJC_OLD_DISPATCH_PROTOTYPES=1 -fasm-blocks -g");
}

TEST("no module warnings without modules") {
  settings::Table table = makeTable();
  table.push("CLANG_ENABLE_MODULES", "NO");
  const std::string flags =
      getArguments(table, plan::LANGUAGE_C);
  CHECK_NOT_CONTAINS(flags, "non-modular");
  CHECK_CONTAINS(flags, "-fno-color-diagnostics -Wno-trigraphs ");
}

// Measured on macOS 26: COLOR_DIAGNOSTICS=YES gives -fcolor-diagnostics,
// with the output on a terminal or not.
TEST("COLOR_DIAGNOSTICS") {
  settings::Table table = makeTable();
  table.push("COLOR_DIAGNOSTICS", "YES");
  CHECK_CONTAINS(getArguments(table, plan::LANGUAGE_C),
                 "-fmacro-backtrace-limit=0 -fcolor-diagnostics "
                 "-Wnon-modular-include-in-framework-module ");
  table.push("COLOR_DIAGNOSTICS", "NO");
  CHECK_CONTAINS(getArguments(table, plan::LANGUAGE_C),
                 "-fmacro-backtrace-limit=0 -fno-color-diagnostics "
                 "-Wnon-modular-include-in-framework-module ");
}

// The values of warning settings as in Apple's logs of the configurations
// of warn-flags.
TEST("a warning setting changes the warning") {
  settings::Table table = makeTable();
  table.push("GCC_WARN_UNUSED_VARIABLE", "YES");
  table.push("GCC_WARN_UNUSED_VALUE", "NO");
  table.push("GCC_WARN_UNINITIALIZED_AUTOS", "YES_AGGRESSIVE");
  table.push("CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION", "YES");
  table.push("GCC_TREAT_WARNINGS_AS_ERRORS", "YES");
  table.push("GCC_STRICT_ALIASING", "NO");
  std::string flags =
      getArguments(table, plan::LANGUAGE_C);
  CHECK_CONTAINS(flags, " -Wno-trigraphs -Werror "
                        "-Wno-missing-field-initializers ");
  CHECK_CONTAINS(flags, " -Wno-unused-label -Wno-unused-parameter "
                        "-Wunused-variable -Wno-unused-value ");
  CHECK_CONTAINS(flags, " -Wno-empty-body -Wuninitialized "
                        "-Wconditional-uninitialized -Wno-unknown-pragmas ");
  // The other conversion warnings follow -Wconversion by default.
  CHECK_CONTAINS(flags, " -Wconversion -Wconstant-conversion "
                        "-Wint-conversion -Wbool-conversion "
                        "-Wenum-conversion -Wfloat-conversion ");
  CHECK_CONTAINS(getArguments(table, plan::LANGUAGE_C),
                 "-fno-strict-aliasing ");

  // YES_ERROR replaces the warning; YES of the return type has none.
  table.push("GCC_WARN_ABOUT_RETURN_TYPE", "YES_ERROR");
  table.push("CLANG_WARN_INT_CONVERSION", "YES_ERROR");
  flags = getArguments(table, plan::LANGUAGE_C);
  CHECK_CONTAINS(flags, " -Wno-missing-prototypes -Werror=return-type "
                        "-Wno-missing-braces ");
  CHECK_CONTAINS(flags, " -Wconstant-conversion -Werror=int-conversion "
                        "-Wbool-conversion ");
  table.push("GCC_WARN_ABOUT_RETURN_TYPE", "YES");
  flags = getArguments(table, plan::LANGUAGE_C);
  CHECK_CONTAINS(flags, " -Wno-missing-prototypes -Wno-missing-braces ");

  table.push("GCC_ENABLE_TRIGRAPHS", "YES");
  CHECK_NOT_CONTAINS(getArguments(table, plan::LANGUAGE_C),
                     "-Wno-trigraphs");
  CHECK_CONTAINS(getArguments(table, plan::LANGUAGE_C),
                 " -gmodules -trigraphs -fpascal-strings ");
}

TEST("languages") {
  plan::Language language = plan::LANGUAGE_C;
  CHECK(plan::parseLanguage("objective-c++", language));
  CHECK_EQ(plan::getLanguageName(language), "objective-c++");
  CHECK(plan::parseLanguage("assembler-with-cpp", language));
  CHECK_EQ(plan::getLanguageName(language), "assembler-with-cpp");
  CHECK(!plan::parseLanguage("swift", language));
}

TEST("the optimization level without GCC_OPTIMIZATION_LEVEL") {
  // Apple's -showBuildSettings of cxx-rel (Release) does not list the
  // setting; its log has -Os.
  settings::Table table = makeTable();
  table.remove("GCC_OPTIMIZATION_LEVEL");
  CHECK_EQ(plan::getOptimizationLevel(table), "s");
  CHECK_CONTAINS(getArguments(table, plan::LANGUAGE_C),
                 " -Os ");
}

TEST("the hardening mode of libc++") {
  // As in Apple's logs of cxx-rel: -O0 gives DEBUG by default, the other
  // levels none, and CLANG_CXX_STANDARD_LIBRARY_HARDENING sets the mode.
  settings::Table table = makeTable();
  table.push("CLANG_CXX_LIBRARY", "libc++");
  const std::string debug =
      "-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG";
  CHECK_CONTAINS(getArguments(table, plan::LANGUAGE_CXX),
                 debug);
  CHECK_NOT_CONTAINS(getArguments(table, plan::LANGUAGE_C),
                     "HARDENING");

  table.push("GCC_OPTIMIZATION_LEVEL", "s");
  CHECK_NOT_CONTAINS(getArguments(table, plan::LANGUAGE_CXX),
                     "HARDENING");

  table.push("CLANG_CXX_STANDARD_LIBRARY_HARDENING", "extensive");
  CHECK_CONTAINS(getArguments(table, plan::LANGUAGE_CXX),
                 " -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE "
                 "-fpascal-strings -Os ");
}

TEST("values other than YES and NO") {
  // A boolean is YES if its first letter says so; a warning that knows
  // YES_ERROR has no argument for a value that is none of its own.
  settings::Table table = makeTable();
  table.push("GCC_WARN_SHADOW", "yellow");
  table.push("GCC_WARN_UNUSED_LABEL", "2");
  table.push("GCC_WARN_UNUSED_FUNCTION", "ON");
  table.push("GCC_WARN_ABOUT_RETURN_TYPE", "yes");
  table.push("GCC_SYMBOLS_PRIVATE_EXTERN", "");
  const std::string flags = getArguments(table, plan::LANGUAGE_C);
  CHECK_CONTAINS(flags, " -Wshadow ");
  CHECK_CONTAINS(flags, " -Wno-unused-function -Wunused-label ");
  CHECK_NOT_CONTAINS(flags, "return-type");
  CHECK_NOT_CONTAINS(flags, "-fvisibility");
}

TEST("the arguments in front of the response file") {
  CHECK_EQ(join(plan::sortCompilerArguments(
               {"-target", "arm64-apple-macos11.0", "-std=gnu11", "-Wall",
                "-O0", "-include", "prefix.h", "-DA", "-Wno-all", "-w"})),
           "-target arm64-apple-macos11.0 -Wall -include prefix.h -Wno-all "
           "-w -std=gnu11 -O0 -DA");
}

TEST("the order of the linker arguments") {
  settings::Table table = makeTable();
  table.push("MACH_O_TYPE", "mh_execute");
  table.push("OBJECT_FILE_DIR", "/o");
  table.push("CURRENT_VARIANT", "normal");
  table.push("PRODUCT_NAME", "t");
  table.push("DEBUG_INFORMATION_FORMAT", "");
  table.push("GCC_GENERATE_DEBUGGING_SYMBOLS", "NO");
  table.push("LD_WARN_DUPLICATE_LIBRARIES", "YES");
  CHECK_EQ(join(plan::getLinkOptions(table, plan::LINK_BEFORE_PATHS)),
           "-isysroot /sdk -O0 -Xlinker -warn_duplicate_libraries");

  table.push("LD_ENTRY_POINT", "_main");
  table.push("ORDER_FILE", "order.txt");
  table.push("DEAD_CODE_STRIPPING", "YES");
  table.push("KEEP_PRIVATE_EXTERNS", "YES");
  table.push("LD_RUNPATH_SEARCH_PATHS", "@loader_path/a @loader_path/b");
  table.push("EXPORTED_SYMBOLS_FILE", "exp.txt");
  table.push("INIT_ROUTINE", "_init_me");
  table.push("LD_EXPORT_GLOBAL_SYMBOLS", "YES");
  CHECK_EQ(join(plan::getLinkOptions(table, plan::LINK_AFTER_PATHS)),
           "-filelist /o-normal/x86_64/t.LinkFileList -init _init_me "
           "-exported_symbols_list exp.txt -Xlinker -rpath -Xlinker "
           "@loader_path/a -Xlinker -rpath -Xlinker @loader_path/b "
           "-keep_private_externs -Xlinker -dead_strip -Xlinker "
           "-order_file -Xlinker order.txt -rdynamic -Xlinker "
           "-no_deduplicate -e _main");

  // The quote without an end does not reach into the next setting.
  table.push("OTHER_LDFLAGS", "-lz");
  table.push("LD_FLAGS", "\"-Wl,-a");
  table.push("OTHER_LDFLAGS_x86_64", "-Wl,-b");
  CHECK_EQ(join(plan::getLinkOptions(table, plan::LINK_OTHER)),
           "-Wl,-a -lz -Wl,-b");

  // Options of the compiler that the link needs as well.
  table.push("CLANG_ENABLE_OBJC_ARC", "YES");
  table.push("ENABLE_ADDRESS_SANITIZER", "YES");
  CHECK_CONTAINS(join(plan::getLinkerDriverOptions(
                     table, {plan::LANGUAGE_C, plan::LANGUAGE_OBJC})),
                 "-fobjc-arc -fobjc-link-runtime -fsanitize=address");
  CHECK_NOT_CONTAINS(
      join(plan::getLinkerDriverOptions(table, {plan::LANGUAGE_C})),
      "-fobjc");
}

TEST("duplicate libraries are not reported by default") {
  const settings::Table table = makeTable();
  CHECK_CONTAINS(join(plan::getLinkOptions(table, plan::LINK_BEFORE_PATHS)),
                 "-Xlinker -no_warn_duplicate_libraries");
}

TEST("a mergeable library gets its data, or a hook for debugging") {
  settings::Table table = makeTable();
  table.push("MACH_O_TYPE", "mh_dylib");
  table.push("MERGEABLE_LIBRARY", "YES");
  const auto link = [&table]() {
    return join(plan::getLinkOptions(table, plan::LINK_AFTER_PATHS));
  };

  CHECK_CONTAINS(link(), "-Xlinker -add_mergeable_debug_hook");
  CHECK_NOT_CONTAINS(link(), "-make_mergeable");

  table.push("MAKE_MERGEABLE", "YES");
  CHECK_CONTAINS(link(), "-Xlinker -make_mergeable -Xlinker "
                         "-add_mergeable_debug_hook");

  table.push("GCC_OPTIMIZATION_LEVEL", "s");
  table.push("MAKE_MERGEABLE", "NO");
  CHECK_CONTAINS(link(), "-Xlinker -make_mergeable");
  CHECK_NOT_CONTAINS(link(), "debug_hook");

  // Once, although two settings ask for it.
  table.push("MAKE_MERGEABLE", "YES");
  CHECK_CONTAINS(link(), "-make_mergeable");
  CHECK_EQ(link().find("-make_mergeable"), link().rfind("-make_mergeable"));

  table.push("SWIFT_OPTIMIZATION_LEVEL", "-Onone");
  CHECK_CONTAINS(link(), "debug_hook");

  // Apple's linker takes the hook only for a dynamic library.
  table.push("MACH_O_TYPE", "mh_execute");
  CHECK_NOT_CONTAINS(link(), "debug_hook");
}

TEST("container overflow detection is switched off as the SDK asks") {
  settings::Table table = makeTable();
  table.push("ENABLE_ADDRESS_SANITIZER", "YES");
  table.push("SDK_VERSION", "26.5");
  CHECK_CONTAINS(join(plan::getCompilerOptions(table, plan::LANGUAGE_CXX)),
                 "-D_LIBCPP_HAS_NO_ASAN -D_LIBCPP_HAS_ASAN=0");

  table.push("SDK_VERSION", "27.0");
  const std::string flags =
      join(plan::getCompilerOptions(table, plan::LANGUAGE_CXX));
  CHECK_CONTAINS(flags, "-D__SANITIZER_DISABLE_CONTAINER_OVERFLOW__");
  CHECK_NOT_CONTAINS(flags, "_LIBCPP_HAS_ASAN");

  table.push("CLANG_ADDRESS_SANITIZER_CONTAINER_OVERFLOW", "YES");
  CHECK_NOT_CONTAINS(
      join(plan::getCompilerOptions(table, plan::LANGUAGE_CXX)),
      "CONTAINER_OVERFLOW");
}

TEST("the link gets the options of profiles and fuzzing as Xcode's") {
  settings::Table table = makeTable();
  table.push("CLANG_COVERAGE_MAPPING", "YES");
  table.push("CLANG_INSTRUMENT_FOR_OPTIMIZATION_PROFILING", "YES");
  table.push("CLANG_LIBFUZZER", "YES");
  const std::string link =
      join(plan::getLinkerDriverOptions(table, {plan::LANGUAGE_C}));
  CHECK_CONTAINS(link, "-fprofile-instr-generate");
  CHECK_EQ(link.find("-fprofile-instr-generate"),
           link.rfind("-fprofile-instr-generate"));
  CHECK_CONTAINS(link, "-fsanitize=fuzzer");
  CHECK_NOT_CONTAINS(link, "pc-table");
}

TEST("the arguments of libtool") {
  settings::Table table = makeTable();
  table.push("OBJECT_FILE_DIR", "/o");
  table.push("OBJECT_FILE_DIR_normal", "/o-normal-asan");
  table.push("CURRENT_VARIANT", "normal");
  table.push("PRODUCT_NAME", "t");
  table.push("EXPORTED_SYMBOLS_FILE", "exp.txt");
  table.push("OTHER_LIBTOOLFLAGS", "-no_warning_for_no_symbols");
  table.push("PRODUCT_SPECIFIC_LIBTOOLFLAGS", "-v");
  CHECK_EQ(join(plan::getLinkOptions(table, plan::LINK_ARCHIVE)),
           "-filelist /o-normal/x86_64/t.LinkFileList "
           "-no_warning_for_no_symbols -v -exported_symbols_list exp.txt "
           "-dependency_info "
           "/o-normal-asan/x86_64/t_libtool_dependency_info.dat");
}
