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



// The compiler arguments of src/plan/flags.cpp. The expected arguments are
// those of the build logs of Apple's xcodebuild 26.6 (tool, cxx-tool,
// objc-tool, framework and static-lib of the oracle).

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

TEST("the warnings of a C file") {
  const settings::Table table = makeTable();
  CHECK_EQ(join(plan::getWarningFlags(table, plan::LANGUAGE_C, false)),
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
           "-Wno-implicit-fallthrough -isysroot /sdk");
  CHECK_EQ(join(plan::getWarningFlags(table, plan::LANGUAGE_C, true)),
           "-fstrict-aliasing -Wdeprecated-declarations -Wno-sign-conversion "
           "-Wno-infinite-recursion -Wno-comma "
           "-Wno-block-capture-autoreleasing -Wno-strict-prototypes "
           "-Wno-semicolon-before-method-body");
}

TEST("the warnings of a C++ file") {
  const settings::Table table = makeTable();
  CHECK_EQ(join(plan::getWarningFlags(table, plan::LANGUAGE_CXX, false)),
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
           "-Wno-implicit-fallthrough -isysroot /sdk");
  CHECK_EQ(join(plan::getWarningFlags(table, plan::LANGUAGE_CXX, true)),
           "-fstrict-aliasing -Wdeprecated-declarations -Winvalid-offsetof "
           "-Wno-sign-conversion -Wno-infinite-recursion -Wno-move "
           "-Wno-comma -Wno-block-capture-autoreleasing "
           "-Wno-strict-prototypes -Wno-range-loop-analysis "
           "-Wno-semicolon-before-method-body");
}

TEST("the warnings of an Objective-C file") {
  const settings::Table table = makeTable();
  CHECK_EQ(join(plan::getWarningFlags(table, plan::LANGUAGE_OBJC, false)),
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
           "-Wno-implicit-fallthrough -isysroot /sdk");
  CHECK_EQ(join(plan::getWarningFlags(table, plan::LANGUAGE_OBJC, true)),
           "-fstrict-aliasing -Wprotocol -Wdeprecated-declarations "
           "-Wno-sign-conversion -Wno-infinite-recursion -Wno-comma "
           "-Wno-block-capture-autoreleasing -Wno-strict-prototypes "
           "-Wno-semicolon-before-method-body");
}

TEST("no module warnings without modules") {
  settings::Table table = makeTable();
  table.push("CLANG_ENABLE_MODULES", "NO");
  const std::string flags =
      join(plan::getWarningFlags(table, plan::LANGUAGE_C, false));
  CHECK_NOT_CONTAINS(flags, "non-modular");
  CHECK_CONTAINS(flags, "-fno-color-diagnostics -Wno-trigraphs ");
}

// Measured on macOS 26: COLOR_DIAGNOSTICS=YES gives -fcolor-diagnostics,
// with the output on a terminal or not.
TEST("COLOR_DIAGNOSTICS") {
  settings::Table table = makeTable();
  table.push("COLOR_DIAGNOSTICS", "YES");
  CHECK_CONTAINS(join(plan::getWarningFlags(table, plan::LANGUAGE_C, false)),
                 "-fmacro-backtrace-limit=0 -fcolor-diagnostics "
                 "-Wnon-modular-include-in-framework-module ");
  table.push("COLOR_DIAGNOSTICS", "NO");
  CHECK_CONTAINS(join(plan::getWarningFlags(table, plan::LANGUAGE_C, false)),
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
      join(plan::getWarningFlags(table, plan::LANGUAGE_C, false));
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
  CHECK_CONTAINS(join(plan::getWarningFlags(table, plan::LANGUAGE_C, true)),
                 "-fno-strict-aliasing ");

  // YES_ERROR replaces the warning; YES of the return type has none.
  table.push("GCC_WARN_ABOUT_RETURN_TYPE", "YES_ERROR");
  table.push("CLANG_WARN_INT_CONVERSION", "YES_ERROR");
  flags = join(plan::getWarningFlags(table, plan::LANGUAGE_C, false));
  CHECK_CONTAINS(flags, " -Wno-missing-prototypes -Werror=return-type "
                        "-Wno-missing-braces ");
  CHECK_CONTAINS(flags, " -Wconstant-conversion -Werror=int-conversion "
                        "-Wbool-conversion ");
  table.push("GCC_WARN_ABOUT_RETURN_TYPE", "YES");
  flags = join(plan::getWarningFlags(table, plan::LANGUAGE_C, false));
  CHECK_CONTAINS(flags, " -Wno-missing-prototypes -Wno-missing-braces ");

  // Trigraphs are a language flag.
  table.push("GCC_ENABLE_TRIGRAPHS", "YES");
  CHECK_NOT_CONTAINS(join(plan::getWarningFlags(table, plan::LANGUAGE_C,
                                                false)),
                     "trigraphs");
  CHECK_CONTAINS(join(plan::getLanguageFlags(table, plan::LANGUAGE_C)),
                 " -gmodules -trigraphs -fpascal-strings ");
}

TEST("the language arguments of a C file") {
  settings::Table table = makeTable();
  CHECK_EQ(join(plan::getLanguageFlags(table, plan::LANGUAGE_C)),
           "-std=gnu11 -fmodules -gmodules -fpascal-strings -O0 -DDEBUG=1 "
           "-fasm-blocks -g -fvisibility=hidden");

  // Only x86 has -fasm-blocks; a static library has no -gmodules and,
  // like a dynamic library, no -fvisibility=hidden.
  table.push("CURRENT_ARCH", "arm64");
  table.push("CLANG_ENABLE_MODULE_DEBUGGING", "NO");
  table.push("GCC_SYMBOLS_PRIVATE_EXTERN", "NO");
  CHECK_EQ(join(plan::getLanguageFlags(table, plan::LANGUAGE_C)),
           "-std=gnu11 -fmodules -fpascal-strings -O0 -DDEBUG=1 -g");
}

TEST("the language arguments of a C++ file") {
  settings::Table table = makeTable();
  table.push("CLANG_CXX_LANGUAGE_STANDARD", "gnu++17");
  table.push("CLANG_CXX_LIBRARY", "libc++");
  table.push("GCC_INLINES_ARE_PRIVATE_EXTERN", "YES");
  CHECK_EQ(join(plan::getLanguageFlags(table, plan::LANGUAGE_CXX)),
           "-std=gnu++17 -stdlib=libc++ -fmodules -fno-cxx-modules "
           "-gmodules "
           "-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG "
           "-fpascal-strings -O0 -DDEBUG=1 -fasm-blocks -g "
           "-fvisibility=hidden -fvisibility-inlines-hidden");
}

TEST("the language arguments of an Objective-C file of a framework") {
  settings::Table table = makeTable();
  table.push("CLANG_ENABLE_OBJC_ARC", "YES");
  table.push("DEFINES_MODULE", "YES");
  table.push("PRODUCT_MODULE_NAME", "MyFW");
  table.push("GCC_SYMBOLS_PRIVATE_EXTERN", "NO");
  CHECK_EQ(join(plan::getLanguageFlags(table, plan::LANGUAGE_OBJC)),
           "-std=gnu11 -fobjc-arc -fmodules -gmodules -fmodule-name=MyFW "
           "-fpascal-strings -O0 -DDEBUG=1 "
           "-DOBJC_OLD_DISPATCH_PROTOTYPES=1 -fasm-blocks -g");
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
  CHECK_CONTAINS(join(plan::getLanguageFlags(table, plan::LANGUAGE_C)),
                 " -Os ");
}

TEST("the hardening mode of libc++") {
  // As in Apple's logs of cxx-rel: -O0 gives DEBUG by default, the other
  // levels none, and CLANG_CXX_STANDARD_LIBRARY_HARDENING sets the mode.
  settings::Table table = makeTable();
  table.push("CLANG_CXX_LIBRARY", "libc++");
  const std::string debug =
      "-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG";
  CHECK_CONTAINS(join(plan::getLanguageFlags(table, plan::LANGUAGE_CXX)),
                 debug);
  CHECK_NOT_CONTAINS(join(plan::getLanguageFlags(table, plan::LANGUAGE_C)),
                     "HARDENING");

  table.push("GCC_OPTIMIZATION_LEVEL", "s");
  CHECK_NOT_CONTAINS(join(plan::getLanguageFlags(table, plan::LANGUAGE_CXX)),
                     "HARDENING");

  table.push("CLANG_CXX_STANDARD_LIBRARY_HARDENING", "extensive");
  CHECK_CONTAINS(join(plan::getLanguageFlags(table, plan::LANGUAGE_CXX)),
                 " -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE "
                 "-fpascal-strings -Os ");
}
