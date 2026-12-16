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


#include "plan/flags.h"

#include <cctype>
#include <string>
#include <vector>

namespace plan {
namespace {

// The languages an option applies to. The order of the arguments for
// Objective-C++ is not measured: it gets the options of C++ and of
// Objective-C, those of C++ first.
enum {
  C = 1 << LANGUAGE_C,
  CXX = 1 << LANGUAGE_CXX,
  OBJC = 1 << LANGUAGE_OBJC,
  OBJCXX = 1 << LANGUAGE_OBJCXX,
  ASSEMBLER = 1 << LANGUAGE_ASSEMBLER,
  ALL = C | CXX | OBJC | OBJCXX | ASSEMBLER,
  CXX_FAMILY = CXX | OBJCXX,
  OBJC_FAMILY = OBJC | OBJCXX,
};

enum Kind {
  // -W<name> for YES and YES_AGGRESSIVE, -Wno-<name> for NO, and
  // -Werror=<name> for YES_ERROR, as in Clang.xcspec.
  WARNING,
  // The same, but no argument for YES (GCC_WARN_ABOUT_RETURN_TYPE).
  WARNING_OFF_ONLY,
  // -W<name> -Werror=<name> unless the value is YES
  // (CLANG_ALLOW_NON_MODULAR_INCLUDES_IN_FRAMEWORK_MODULES).
  ERROR_UNLESS_ALLOWED,
  // The argument itself if the value is YES.
  FLAG,
  // -f<name> for YES, -fno-<name> for NO.
  SWITCH,
  // -isysroot <SDKROOT>, which Xcode's specification puts between the
  // warnings.
  SYSROOT,
};

struct Option {
  Kind kind;
  // The build setting that sets the option, or empty if the option has
  // none that is known.
  const char *setting;
  // What the option is without a value for the setting; a reference to
  // another setting, which has the value NO if it has none.
  const char *value;
  // The name of the warning, or the argument.
  const char *name;
  unsigned languages;
  // The option is only there if CLANG_ENABLE_MODULES is YES.
  bool modulesOnly;
};

// The names of the settings are those of Xcode's build settings reference
// and of Clang.xcspec, not measured: -showBuildSettings does not print
// them. An empty name is an option whose setting is not known. The
// defaults and the order are from the build logs (warn-flags measures
// every setting).
const Option CommonOptions[] = {
    {FLAG, "", "YES", "-fmessage-length=0", ALL, false},
    {FLAG, "", "YES", "-fdiagnostics-show-note-include-stack", ALL, false},
    {FLAG, "", "YES", "-fmacro-backtrace-limit=0", ALL, false},
    {SWITCH, "COLOR_DIAGNOSTICS", "NO", "color-diagnostics", ALL, false},
};

const Option WarningsBeforeSysroot[] = {
    {ERROR_UNLESS_ALLOWED,
     "CLANG_ALLOW_NON_MODULAR_INCLUDES_IN_FRAMEWORK_MODULES", "NO",
     "non-modular-include-in-framework-module", ALL, true},
    // -trigraphs for YES is among the language flags.
    {WARNING_OFF_ONLY, "GCC_ENABLE_TRIGRAPHS", "NO", "trigraphs", ALL, false},
    {FLAG, "GCC_TREAT_WARNINGS_AS_ERRORS", "NO", "-Werror", ALL, false},
    {WARNING, "GCC_WARN_ABOUT_MISSING_FIELD_INITIALIZERS", "NO",
     "missing-field-initializers", ALL, false},
    {WARNING, "GCC_WARN_ABOUT_MISSING_PROTOTYPES", "NO", "missing-prototypes",
     ALL, false},
    {WARNING_OFF_ONLY, "GCC_WARN_ABOUT_RETURN_TYPE", "NO", "return-type",
     ALL, false},
    // Objective-C++ has the Objective-C warnings before those of C++.
    {WARNING, "CLANG_WARN_OBJC_IMPLICIT_ATOMIC_PROPERTIES", "NO",
     "implicit-atomic-properties", OBJC_FAMILY, false},
    {WARNING, "CLANG_WARN_OBJC_INTERFACE_IVARS", "NO", "objc-interface-ivars",
     OBJC_FAMILY, false},
    {WARNING, "CLANG_WARN_OBJC_REPEATED_USE_OF_WEAK", "NO",
     "arc-repeated-use-of-weak", OBJC_FAMILY, false},
    {WARNING, "GCC_WARN_NON_VIRTUAL_DESTRUCTOR", "NO", "non-virtual-dtor",
     CXX_FAMILY, false},
    {WARNING, "GCC_WARN_HIDDEN_VIRTUAL_FUNCTIONS", "NO", "overloaded-virtual",
     CXX_FAMILY, false},
    {WARNING, "CLANG_WARN__EXIT_TIME_DESTRUCTORS", "NO",
     "exit-time-destructors", CXX_FAMILY, false},
    {WARNING, "GCC_WARN_INITIALIZER_NOT_FULLY_BRACKETED", "NO",
     "missing-braces", ALL, false},
    {WARNING, "GCC_WARN_MISSING_PARENTHESES", "YES", "parentheses", ALL,
     false},
    {WARNING, "GCC_WARN_CHECK_SWITCH_STATEMENTS", "YES", "switch", ALL,
     false},
    {WARNING, "GCC_WARN_UNUSED_FUNCTION", "NO", "unused-function", ALL,
     false},
    {WARNING, "GCC_WARN_UNUSED_LABEL", "NO", "unused-label", ALL, false},
    {WARNING, "GCC_WARN_UNUSED_PARAMETER", "NO", "unused-parameter", ALL,
     false},
    {WARNING, "GCC_WARN_UNUSED_VARIABLE", "NO", "unused-variable", ALL,
     false},
    {WARNING, "GCC_WARN_UNUSED_VALUE", "YES", "unused-value", ALL, false},
    {WARNING, "CLANG_WARN_EMPTY_BODY", "NO", "empty-body", ALL, false},
    {WARNING, "GCC_WARN_UNINITIALIZED_AUTOS", "NO", "uninitialized", ALL,
     false},
    {WARNING, "GCC_WARN_UNKNOWN_PRAGMAS", "NO", "unknown-pragmas", ALL,
     false},
    {WARNING, "GCC_WARN_SHADOW", "NO", "shadow", ALL, false},
    {WARNING, "GCC_WARN_FOUR_CHARACTER_CONSTANTS", "NO",
     "four-char-constants", ALL, false},
    {WARNING, "CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION", "NO", "conversion",
     ALL, false},
    {WARNING, "CLANG_WARN_CONSTANT_CONVERSION",
     "$(CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION)", "constant-conversion",
     ALL, false},
    {WARNING, "CLANG_WARN_INT_CONVERSION",
     "$(CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION)", "int-conversion", ALL,
     false},
    {WARNING, "CLANG_WARN_BOOL_CONVERSION",
     "$(CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION)", "bool-conversion", ALL,
     false},
    {WARNING, "CLANG_WARN_ENUM_CONVERSION",
     "$(CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION)", "enum-conversion", ALL,
     false},
    {WARNING, "CLANG_WARN_FLOAT_CONVERSION",
     "$(CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION)", "float-conversion", ALL,
     false},
    {WARNING, "CLANG_WARN_NON_LITERAL_NULL_CONVERSION",
     "$(CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION)",
     "non-literal-null-conversion", ALL, false},
    {WARNING, "CLANG_WARN_OBJC_LITERAL_CONVERSION",
     "$(CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION)", "objc-literal-conversion",
     ALL, false},
    // The default depends on the architecture (src/build/defaults.cpp).
    {WARNING, "GCC_WARN_64_TO_32_BIT_CONVERSION", "NO", "shorten-64-to-32",
     ALL, false},
    {WARNING, "GCC_WARN_ABOUT_POINTER_SIGNEDNESS", "YES", "pointer-sign",
     C | OBJC, false},
    {WARNING, "GCC_WARN_ABOUT_MISSING_NEWLINE", "NO", "newline-eof", ALL,
     false},
    {WARNING, "GCC_WARN_MULTIPLE_DEFINITION_TYPES_FOR_SELECTOR", "NO",
     "selector", OBJC_FAMILY, false},
    {WARNING, "GCC_WARN_STRICT_SELECTOR_MATCH", "NO", "strict-selector-match",
     OBJC_FAMILY, false},
    {WARNING, "GCC_WARN_UNDECLARED_SELECTOR", "NO", "undeclared-selector",
     OBJC_FAMILY, false},
    {WARNING, "CLANG_WARN_DEPRECATED_OBJC_IMPLEMENTATIONS", "NO",
     "deprecated-implementations", OBJC_FAMILY, false},
    {WARNING, "CLANG_WARN_CXX0X_EXTENSIONS", "NO", "c++11-extensions",
     CXX_FAMILY, false},
    {WARNING, "CLANG_WARN_IMPLICIT_FALLTHROUGH", "NO", "implicit-fallthrough",
     ALL, false},
};

const Option SysrootOption = {SYSROOT, "", "", "", ALL, false};

const Option WarningsAfterSysroot[] = {
    {SWITCH, "GCC_STRICT_ALIASING", "YES", "strict-aliasing", ALL, false},
    {WARNING, "GCC_WARN_ALLOW_INCOMPLETE_PROTOCOL", "YES", "protocol",
     OBJC_FAMILY, false},
    {WARNING, "GCC_WARN_ABOUT_DEPRECATED_FUNCTIONS", "YES",
     "deprecated-declarations", ALL, false},
    {WARNING, "GCC_WARN_ABOUT_INVALID_OFFSETOF_MACRO", "YES",
     "invalid-offsetof", CXX_FAMILY, false},
    {WARNING, "CLANG_WARN_IMPLICIT_SIGN_CONVERSION", "NO", "sign-conversion",
     ALL, false},
    {WARNING, "CLANG_WARN_INFINITE_RECURSION", "NO", "infinite-recursion",
     ALL, false},
    {WARNING, "CLANG_WARN_SUSPICIOUS_MOVE", "NO", "move", CXX_FAMILY, false},
    {WARNING, "CLANG_WARN_COMMA", "NO", "comma", ALL, false},
    {WARNING, "CLANG_WARN_BLOCK_CAPTURE_AUTORELEASING", "NO",
     "block-capture-autoreleasing", ALL, false},
    {WARNING, "CLANG_WARN_STRICT_PROTOTYPES", "NO", "strict-prototypes", ALL,
     false},
    {WARNING, "CLANG_WARN_RANGE_LOOP_ANALYSIS", "NO", "range-loop-analysis",
     CXX_FAMILY, false},
    {WARNING, "CLANG_WARN_SEMICOLON_BEFORE_METHOD_BODY", "NO",
     "semicolon-before-method-body", ALL, false},
};

bool applies(const Option &option, Language language,
             const settings::Table &table) {
  return (option.languages & (1u << language)) &&
         (!option.modulesOnly || table.get("CLANG_ENABLE_MODULES") == "YES");
}

// The value of an option: that of its setting, or the default.
std::string getValue(const Option &option, const settings::Table &table) {
  if (*option.setting && table.isDefined(option.setting) &&
      !table.get(option.setting).empty())
    return table.get(option.setting);

  const std::string value = table.expand(option.value);
  return value.empty() ? "NO" : value;
}

void addOption(const Option &option, Language language,
               const settings::Table &table,
               std::vector<std::string> &flags) {
  if (!applies(option, language, table))
    return;

  const std::string value = getValue(option, table);

  if (option.kind == SYSROOT) {
    flags.push_back("-isysroot");
    flags.push_back(table.get("SDKROOT"));
  } else if (option.kind == FLAG) {
    if (value == "YES")
      flags.push_back(option.name);
  } else if (option.kind == SWITCH) {
    flags.push_back((value == "NO" ? "-fno-" : "-f") +
                    std::string(option.name));
  } else if (option.kind == ERROR_UNLESS_ALLOWED) {
    if (value != "YES") {
      flags.push_back(std::string("-W") + option.name);
      flags.push_back(std::string("-Werror=") + option.name);
    }
  } else if (value == "NO") {
    flags.push_back(std::string("-Wno-") + option.name);
  } else if (value == "YES_ERROR") {
    flags.push_back(std::string("-Werror=") + option.name);
  } else if ((value == "YES" && option.kind == WARNING) ||
             value == "YES_AGGRESSIVE") {
    flags.push_back(std::string("-W") + option.name);

    // GCC_WARN_UNINITIALIZED_AUTOS
    if (value == "YES_AGGRESSIVE")
      flags.push_back("-Wconditional-" + std::string(option.name));
  }
}

template <size_t count>
void addOptions(const Option (&options)[count], Language language,
                const settings::Table &table,
                std::vector<std::string> &flags) {
  for (const Option &option : options)
    addOption(option, language, table, flags);
}

bool isCXX(Language language) {
  return language == LANGUAGE_CXX || language == LANGUAGE_OBJCXX;
}

bool isObjC(Language language) {
  return language == LANGUAGE_OBJC || language == LANGUAGE_OBJCXX;
}

bool isX86(const std::string &arch) {
  return arch == "x86_64" || arch == "i386";
}

} // unnamed namespace

bool parseLanguage(const std::string &name, Language &language) {
  static const struct {
    const char *name;
    Language language;
  } Names[] = {
      {"c", LANGUAGE_C},
      {"c++", LANGUAGE_CXX},
      {"objective-c", LANGUAGE_OBJC},
      {"objective-c++", LANGUAGE_OBJCXX},
      {"assembler-with-cpp", LANGUAGE_ASSEMBLER},
  };

  for (const auto &entry : Names) {
    if (name == entry.name) {
      language = entry.language;
      return true;
    }
  }

  return false;
}

// CLANG_CXX_STANDARD_LIBRARY_HARDENING in upper case, or empty for none:
// by default "DEBUG" for -O0 and, with enhanced security or bounds-safe
// buffers, "FAST" for the other levels (Clang.xcspec; measured with
// cxx-rel).
std::string getHardeningMode(const settings::Table &table) {
  std::string mode = table.get("CLANG_CXX_STANDARD_LIBRARY_HARDENING");

  if (mode.empty()) {
    if (getOptimizationLevel(table) == "0")
      mode = "debug";
    else if (table.get("ENABLE_ENHANCED_SECURITY") == "YES" ||
             table.get("ENABLE_CPLUSPLUS_BOUNDS_SAFE_BUFFERS") == "YES")
      mode = "fast";
  }

  for (char &c : mode)
    c = static_cast<char>(toupper(static_cast<unsigned char>(c)));

  return mode;
}

std::string getLanguageName(Language language) {
  switch (language) {
  case LANGUAGE_C:
    return "c";
  case LANGUAGE_CXX:
    return "c++";
  case LANGUAGE_OBJC:
    return "objective-c";
  case LANGUAGE_OBJCXX:
    return "objective-c++";
  case LANGUAGE_ASSEMBLER:
    break;
  }

  return "assembler-with-cpp";
}

std::string getOptimizationLevel(const settings::Table &table) {
  const std::string level = table.get("GCC_OPTIMIZATION_LEVEL");
  return level.empty() ? "s" : level;
}

std::vector<std::string> getWarningFlags(const settings::Table &table,
                                         Language language,
                                         bool afterSysroot) {
  std::vector<std::string> flags;

  if (afterSysroot) {
    addOptions(WarningsAfterSysroot, language, table, flags);
    return flags;
  }

  addOptions(CommonOptions, language, table, flags);
  addOptions(WarningsBeforeSysroot, language, table, flags);
  addOption(SysrootOption, language, table, flags);
  return flags;
}

std::vector<std::string> getLanguageFlags(const settings::Table &table,
                                          Language language) {
  std::vector<std::string> flags;
  const bool cxx = isCXX(language);
  const std::string standard =
      table.get(cxx ? "CLANG_CXX_LANGUAGE_STANDARD"
                    : "GCC_C_LANGUAGE_STANDARD");
  const std::string library = table.get("CLANG_CXX_LIBRARY");

  // Assembler sources get no language standard and no -fmodules, but
  // -gmodules (measured with objcxx-asm).
  const bool assembler = language == LANGUAGE_ASSEMBLER;

  if (!assembler && !standard.empty() && standard != "compiler-default")
    flags.push_back("-std=" + standard);

  if (cxx && !library.empty() && library != "compiler-default")
    flags.push_back("-stdlib=" + library);

  if (isObjC(language) && table.get("CLANG_ENABLE_OBJC_ARC") == "YES")
    flags.push_back("-fobjc-arc");

  if (table.get("CLANG_ENABLE_MODULES") == "YES") {
    if (!assembler)
      flags.push_back("-fmodules");

    // Measured for C++ sources of projects with modules.
    if (cxx)
      flags.push_back("-fno-cxx-modules");

    if (table.get("CLANG_ENABLE_MODULE_DEBUGGING") != "NO")
      flags.push_back("-gmodules");
  }

  if (table.get("DEFINES_MODULE") == "YES")
    flags.push_back("-fmodule-name=" + table.get("PRODUCT_MODULE_NAME"));

  // Measured without a module name (warn-flags, AllYes).
  if (table.get("GCC_ENABLE_TRIGRAPHS") == "YES")
    flags.push_back("-trigraphs");

  if (cxx) {
    const std::string mode = getHardeningMode(table);

    if (!mode.empty())
      flags.push_back("-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_" +
                      mode);
  }

  if (table.get("GCC_ENABLE_PASCAL_STRINGS") != "NO")
    flags.push_back("-fpascal-strings");

  flags.push_back("-O" + getOptimizationLevel(table));

  for (const std::string &definition :
       settings::splitList(table.get("GCC_PREPROCESSOR_DEFINITIONS")))
    flags.push_back("-D" + definition);

  if (isObjC(language))
    flags.push_back("-DOBJC_OLD_DISPATCH_PROTOTYPES=1");

  if (isX86(table.get("CURRENT_ARCH")))
    flags.push_back("-fasm-blocks");

  if (!table.get("DEBUG_INFORMATION_FORMAT").empty() &&
      table.get("GCC_GENERATE_DEBUGGING_SYMBOLS") != "NO")
    flags.push_back("-g");

  if (table.get("GCC_SYMBOLS_PRIVATE_EXTERN") == "YES")
    flags.push_back("-fvisibility=hidden");

  if (cxx && table.get("GCC_INLINES_ARE_PRIVATE_EXTERN") == "YES")
    flags.push_back("-fvisibility-inlines-hidden");

  // The SDKs of the simulators set OBJC_ABI_VERSION = 2 and
  // GCC_OBJC_LEGACY_DISPATCH = YES (measured with ios-app for the iOS
  // simulator).
  if (isObjC(language)) {
    const std::string abi = table.isDefined("GCC_OBJC_ABI_VERSION")
                                ? table.get("GCC_OBJC_ABI_VERSION")
                                : table.get("OBJC_ABI_VERSION");

    if (!abi.empty())
      flags.push_back("-fobjc-abi-version=" + abi);

    if (table.get("GCC_OBJC_LEGACY_DISPATCH") == "YES")
      flags.push_back("-fobjc-legacy-dispatch");
  }

  return flags;
}

} // namespace plan
