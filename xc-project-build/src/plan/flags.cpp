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


#include "plan/flags.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "sdk/sdk.h"
#include "settings/table.h"

namespace plan {
namespace {

// The languages an option applies to.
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
  // 'yes' or 'no' are the arguments for the value of a boolean.
  BOOL,
  // -W<yes> or -Wno-<yes> for a boolean.
  WARNING,
  // The same for YES and NO, and -Werror=<yes> for YES_ERROR. Other values
  // have no argument.
  WARNING_OR_ERROR,
  // The same without an argument for YES, which is Clang's default.
  WARNING_IS_DEFAULT,
  // 'yes' is a list "value:arguments|value:arguments|*:arguments". '*' is
  // for all other values but an empty one, and a '$' in its arguments
  // stands for the value.
  CHOICE,
  // 'yes' with the value for '$'.
  FORMAT,
  // The same for each element of a list.
  LIST,
};

typedef bool (*Condition)(const settings::Table &table);

struct Option {
  Kind kind;
  const char *setting;
  // What the option is without the setting; can refer to other settings.
  const char *value;
  const char *yes;
  const char *no;
  unsigned languages;
  // nullptr if the option is always there.
  Condition condition;
  // The arguments for the linker for YES or, with CHOICE, a list as in
  // 'yes', if the target has a source in one of the languages.
  const char *linker;
};

bool isX86(const settings::Table &table) {
  const std::string arch = table.get("CURRENT_ARCH");
  return arch == "x86_64" || arch == "i386";
}

bool usesModules(const settings::Table &table) {
  return table.isYes("CLANG_ENABLE_MODULES");
}

bool definesModule(const settings::Table &table) {
  return usesModules(table) && table.isYes("DEFINES_MODULE");
}

bool hasNoCXXModules(const settings::Table &table) {
  const std::string standard = table.get("CLANG_CXX_LANGUAGE_STANDARD");

  if (usesModules(table))
    return true;

  if (standard.empty())
    return false;

  for (const char *old :
       {"c++98", "gnu++98", "c++0x", "gnu++0x", "c++14", "gnu++14", "c++17",
        "gnu++17", "compiler-default"}) {
    if (standard == old)
      return false;
  }

  return true;
}

bool hasDebugInfo(const settings::Table &table) {
  return !table.isDefined("GCC_GENERATE_DEBUGGING_SYMBOLS") ||
         table.isYes("GCC_GENERATE_DEBUGGING_SYMBOLS");
}

bool hasDebugFormat(const settings::Table &table) {
  return hasDebugInfo(table) &&
         !table.get("DEBUG_INFORMATION_FORMAT").empty();
}

bool hasModuleDebugging(const settings::Table &table) {
  return hasDebugInfo(table) &&
         (usesModules(table) ||
          (!table.get("GCC_PREFIX_HEADER").empty() &&
           table.isYes("GCC_PRECOMPILE_PREFIX_HEADER")));
}

bool isNotFast(const settings::Table &table) {
  return getOptimizationLevel(table) != "fast";
}

bool usesASan(const settings::Table &table) {
  return table.isYes("ENABLE_ADDRESS_SANITIZER");
}

bool usesUBSan(const settings::Table &table) {
  return table.isYes("ENABLE_UNDEFINED_BEHAVIOR_SANITIZER");
}

bool usesFuzzer(const settings::Table &table) {
  return table.isYes("ENABLE_LIBFUZZER");
}

bool hasNoFuzzer(const settings::Table &table) { return !usesFuzzer(table); }

bool trapsObjectSize(const settings::Table &table) {
  return table.isYes(
             "CLANG_UNDEFINED_BEHAVIOR_SANITIZER_TRAP_ON_SECURITY_ISSUES") &&
         getOptimizationLevel(table) != "0";
}

bool hasCoverage(const settings::Table &table) {
  return !table.isDefined("CLANG_ENABLE_CODE_COVERAGE") ||
         table.isYes("CLANG_ENABLE_CODE_COVERAGE");
}

bool canUseProfile(const settings::Table &table) {
  return !table.isYes("CLANG_INSTRUMENT_FOR_OPTIMIZATION_PROFILING") &&
         !table.isYes("CLANG_COVERAGE_MAPPING");
}

bool usesEnhancedSecurity(const settings::Table &table) {
  return table.isYes("ENABLE_ENHANCED_SECURITY");
}

// Only the libc++ of the SDKs from version 27 on knows
// __SANITIZER_DISABLE_CONTAINER_OVERFLOW__.
bool usesASanBeforeSDK27(const settings::Table &table) {
  const std::string version = table.get("SDK_VERSION");
  return usesASan(table) &&
         (version.empty() || !sdk::isVersionAtLeast(version, "27"));
}

bool usesASanSinceSDK27(const settings::Table &table) {
  return usesASan(table) && !usesASanBeforeSDK27(table);
}

const char StandardLibrary[] = "libstdc++:|compiler-default:|*:-stdlib=$";
const char TypedAllocators[] =
    "YES:-ftyped-cxx-new-delete -ftyped-cxx-delete|"
    "NO:-fno-typed-cxx-new-delete -fno-typed-cxx-delete";
const char TypedAllocatorsLinker[] =
    "YES:-ftyped-cxx-new-delete -ftyped-cxx-delete";
const char DefaultConversion[] =
    "$(CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION:default=NO)";
const char SecurityWarnings[] =
    "$(ENABLE_SECURITY_COMPILER_WARNINGS:default="
    "$(ENABLE_ENHANCED_SECURITY:default=NO))";
const char SecurityTraps[] =
    "-fsanitize=signed-integer-overflow,unsigned-integer-overflow,"
    "implicit-conversion,bounds,pointer-overflow "
    "-fsanitize-trap=signed-integer-overflow,unsigned-integer-overflow,"
    "implicit-conversion,bounds,pointer-overflow";

// Names in the place of a default value that getDefault() works out.
const char UnsafeBuffers[] = "<unsafe buffers>";
const char Hardening[] = "<hardening>";
const char AutoVarInit[] = "<auto var init>";
const char VectorInstructions[] = "<vector instructions>";
const char TypedAllocation[] = "<typed allocation>";

// The options in the order of Xcode's command line, before the search
// paths. The order, the arguments, the defaults and the languages are
// measured with builds that set each setting alone and all of them together
// (see "Generated projects" in tests/README.md).
const Option Options[] = {
    {BOOL, "", "YES", "-fmessage-length=0", "", ALL, nullptr, ""},
    {BOOL, "", "YES", "-fdiagnostics-show-note-include-stack", "", ALL,
     nullptr, ""},
    {BOOL, "", "YES", "-fmacro-backtrace-limit=0", "", ALL, nullptr, ""},
    {BOOL, "CLANG_COLOR_DIAGNOSTICS", "$(COLOR_DIAGNOSTICS)",
     "-fcolor-diagnostics", "-fno-color-diagnostics", ALL, nullptr, ""},
    {BOOL, "GCC_USE_STANDARD_INCLUDE_SEARCHING", "YES", "", "-nostdinc", ALL,
     nullptr, ""},

    // Language and modules.
    {CHOICE, "GCC_C_LANGUAGE_STANDARD", "",
     "ansi:-ansi|compiler-default:|*:-std=$", "", C | OBJC, nullptr, ""},
    {CHOICE, "CLANG_CXX_LANGUAGE_STANDARD", "",
     "c++0x:-std=c++11|gnu++0x:-std=gnu++11|compiler-default:|*:-std=$", "",
     CXX_FAMILY, nullptr, ""},
    {CHOICE, "CLANG_CXX_LIBRARY", "", StandardLibrary, "", CXX_FAMILY,
     nullptr, StandardLibrary},
    {BOOL, "CLANG_ENABLE_OBJC_ARC", "NO", "-fobjc-arc", "", OBJC_FAMILY,
     nullptr, "-fobjc-arc"},
    {BOOL, "CLANG_ENABLE_OBJC_WEAK", "NO", "-fobjc-weak", "", OBJC_FAMILY,
     nullptr, ""},
    {BOOL, "CLANG_LINK_OBJC_RUNTIME", "$(LINK_OBJC_RUNTIME:default=YES)", "",
     "", OBJC_FAMILY, nullptr, "-fobjc-link-runtime"},
    {BOOL, "CLANG_ENABLE_MODULES", "NO", "-fmodules", "",
     ALL & ~ASSEMBLER, nullptr, ""},
    {BOOL, "CLANG_DISABLE_CXX_MODULES", "YES", "-fno-cxx-modules", "",
     CXX_FAMILY, hasNoCXXModules, ""},
    {BOOL, "CLANG_DEBUG_MODULES",
     "$(CLANG_ENABLE_MODULE_DEBUGGING:default=YES)", "-gmodules", "", ALL,
     hasModuleDebugging, ""},
    {BOOL, "CLANG_MODULE_LSV", "NO",
     "-Xclang -fmodules-local-submodule-visibility", "", ALL, usesModules,
     ""},
    {BOOL, "CLANG_MODULES_AUTOLINK", "YES", "", "-fno-autolink", ALL,
     usesModules, ""},
    {BOOL, "CLANG_MODULES_DISABLE_PRIVATE_WARNING", "NO",
     "-Wno-private-module", "", ALL, usesModules, ""},
    {LIST, "CLANG_MODULES_IGNORE_MACROS",
     "$(GCC_PREPROCESSOR_DEFINITIONS_NOT_USED_IN_PRECOMPS)",
     "-fmodules-ignore-macro=$", "", ALL, usesModules, ""},
    {BOOL, "CLANG_MODULES_VALIDATE_SYSTEM_HEADERS", "NO",
     "-fmodules-validate-system-headers", "", ALL, usesModules, ""},
    {BOOL, "CLANG_ALLOW_NON_MODULAR_INCLUDES_IN_FRAMEWORK_MODULES", "NO", "",
     "-Wnon-modular-include-in-framework-module "
     "-Werror=non-modular-include-in-framework-module",
     ALL, usesModules, ""},
    {CHOICE, "PRODUCT_MODULE_NAME", "", "*:-fmodule-name=$", "", ALL,
     definesModule, ""},
    {BOOL, "CLANG_ENABLE_BOUNDS_ATTRIBUTES", "NO", "-fbounds-attributes", "",
     C, nullptr, ""},
    {BOOL, "CLANG_ENABLE_BOUNDS_SAFETY", "$(ENABLE_C_BOUNDS_SAFETY)",
     "-fbounds-safety", "", C, nullptr, ""},
    {BOOL, "CLANG_ENABLE_APP_EXTENSION", "$(APPLICATION_EXTENSION_API_ONLY)",
     "-fapplication-extension", "", ALL, nullptr, "-fapplication-extension"},
    {BOOL, "GCC_CHAR_IS_UNSIGNED_CHAR", "NO", "-funsigned-char", "", ALL,
     nullptr, ""},
    {BOOL, "GCC_ENABLE_ASM_KEYWORD", "YES", "", "-fno-asm", ALL, nullptr,
     ""},
    {BOOL, "GCC_ENABLE_BUILTIN_FUNCTIONS", "YES", "", "-fno-builtin", ALL,
     nullptr, ""},
    {BOOL, "GCC_ENABLE_TRIGRAPHS", "NO", "-trigraphs", "-Wno-trigraphs", ALL,
     nullptr, ""},
    {BOOL, "GCC_ENABLE_CPP_EXCEPTIONS", "YES", "", "-fno-exceptions",
     CXX_FAMILY, nullptr, ""},
    {BOOL, "GCC_ENABLE_CPP_RTTI", "YES", "", "-fno-rtti -fno-sanitize=vptr",
     CXX_FAMILY, nullptr, ""},
    {CHOICE, "CLANG_CXX_STANDARD_LIBRARY_HARDENING", Hardening,
     "none:-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_NONE|"
     "fast:-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST|"
     "extensive:-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE|"
     "debug:-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG",
     "", CXX_FAMILY, nullptr, ""},
    {BOOL, "GCC_ENABLE_PASCAL_STRINGS", "YES", "-fpascal-strings", "", ALL,
     nullptr, ""},
    {BOOL, "GCC_SHORT_ENUMS", "NO", "-fshort-enums", "", ALL, nullptr, ""},
    {BOOL, "GCC_LINK_WITH_DYNAMIC_LIBRARIES", "YES", "", "-static", ALL,
     nullptr, ""},
    {BOOL, "GCC_ENABLE_FLOATING_POINT_LIBRARY_CALLS", "NO", "-msoft-float",
     "", ALL, nullptr, ""},
    {BOOL, "CLANG_ENABLE_CPP_STATIC_DESTRUCTORS", "YES", "",
     "-fno-c++-static-destructors", CXX_FAMILY, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_UNSAFE_BUFFER_USAGE", UnsafeBuffers,
     "unsafe-buffer-usage", "", CXX_FAMILY, nullptr, ""},

    // Code generation.
    {FORMAT, "GCC_OPTIMIZATION_LEVEL", "s", "-O$", "", ALL, nullptr, ""},
    {CHOICE, "LLVM_LTO", "NO", "YES:-flto|YES_THIN:-flto=thin", "", ALL,
     nullptr,
     "YES_THIN:-flto=thin -Xlinker -cache_path_lto -Xlinker "
     "$(OBJROOT)/LTOCache"},
    {BOOL, "GCC_NO_COMMON_BLOCKS", "NO", "-fno-common", "", ALL, nullptr,
     ""},
    {BOOL, "GCC_REUSE_STRINGS", "YES", "", "-fwritable-strings", ALL,
     nullptr, ""},
    {BOOL, "GCC_DYNAMIC_NO_PIC", "NO", "-mdynamic-no-pic", "", ALL, nullptr,
     ""},
    {BOOL, "GCC_ENABLE_KERNEL_DEVELOPMENT", "NO", "-mkernel", "", ALL,
     nullptr, ""},

    // Warnings.
    {BOOL, "GCC_TREAT_WARNINGS_AS_ERRORS", "NO", "-Werror", "", ALL, nullptr,
     ""},
    {BOOL, "GCC_TREAT_INCOMPATIBLE_POINTER_TYPE_WARNINGS_AS_ERRORS", "NO",
     "-Werror=incompatible-pointer-types", "", ALL, nullptr, ""},
    {BOOL, "GCC_TREAT_IMPLICIT_FUNCTION_DECLARATIONS_AS_ERRORS", "NO",
     "-Werror=implicit-function-declaration", "", C | OBJC, nullptr, ""},
    {BOOL, "CLANG_ENABLE_SECURITY_COMPILER_WARNINGS", SecurityWarnings,
     "-Wbuiltin-memcpy-chk-size -Wformat-nonliteral -Warray-bounds "
     "-Warray-bounds-pointer-arithmetic -Wsuspicious-memaccess "
     "-Wsizeof-array-div -Wsizeof-pointer-div -Wreturn-stack-address",
     "", ALL, nullptr, ""},
    {WARNING, "GCC_WARN_ABOUT_MISSING_FIELD_INITIALIZERS", "NO",
     "missing-field-initializers", "", ALL, nullptr, ""},
    {WARNING, "GCC_WARN_ABOUT_MISSING_PROTOTYPES", "NO",
     "missing-prototypes", "", ALL, nullptr, ""},
    {WARNING_IS_DEFAULT, "GCC_WARN_ABOUT_RETURN_TYPE", "NO", "return-type",
     "", ALL, nullptr, ""},
    {BOOL, "CLANG_WARN_DOCUMENTATION_COMMENTS", "NO", "-Wdocumentation", "",
     ALL, nullptr, ""},
    {CHOICE, "CLANG_WARN_UNREACHABLE_CODE", "NO",
     "YES:-Wunreachable-code|YES_AGGRESSIVE:-Wunreachable-code-aggressive",
     "", ALL, nullptr, ""},
    {CHOICE, "CLANG_WARN_QUOTED_INCLUDE_IN_FRAMEWORK_HEADER", "NO",
     "YES:-Wquoted-include-in-framework-header|"
     "YES_ERROR:-Wquoted-include-in-framework-header "
     "-Werror=quoted-include-in-framework-header",
     "", ALL, nullptr, ""},
    {BOOL, "CLANG_WARN_FRAMEWORK_INCLUDE_PRIVATE_FROM_PUBLIC", "NO",
     "-Wframework-include-private-from-public", "", ALL, nullptr, ""},
    {BOOL, "CLANG_WARN_NULLABLE_TO_NONNULL_CONVERSION", "NO",
     "-Wnullable-to-nonnull-conversion", "", ALL, nullptr, ""},
    {WARNING, "CLANG_WARN_OBJC_IMPLICIT_ATOMIC_PROPERTIES", "NO",
     "implicit-atomic-properties", "", OBJC_FAMILY, nullptr, ""},
    {WARNING_IS_DEFAULT, "CLANG_WARN_DIRECT_OBJC_ISA_USAGE", "YES",
     "deprecated-objc-isa-usage", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_OBJC_INTERFACE_IVARS", "NO",
     "objc-interface-ivars", "", OBJC_FAMILY, nullptr, ""},
    {BOOL, "CLANG_WARN_OBJC_MISSING_PROPERTY_SYNTHESIS", "NO",
     "-Wobjc-missing-property-synthesis", "", OBJC_FAMILY, nullptr, ""},
    {WARNING_IS_DEFAULT, "CLANG_WARN_OBJC_ROOT_CLASS", "YES",
     "objc-root-class", "", ALL, nullptr, ""},
    {CHOICE, "CLANG_WARN_OBJC_REPEATED_USE_OF_WEAK", "NO",
     "NO:-Wno-arc-repeated-use-of-weak|"
     "YES:-Warc-repeated-use-of-weak -Wno-arc-maybe-repeated-use-of-weak|"
     "YES_AGGRESSIVE:-Warc-repeated-use-of-weak "
     "-Warc-maybe-repeated-use-of-weak",
     "", OBJC_FAMILY, nullptr, ""},
    {BOOL, "CLANG_WARN_OBJC_EXPLICIT_OWNERSHIP_TYPE", "NO",
     "-Wexplicit-ownership-type", "", OBJC_FAMILY, nullptr, ""},
    {BOOL, "CLANG_WARN_OBJC_IMPLICIT_RETAIN_SELF", "NO",
     "-Wimplicit-retain-self", "", OBJC_FAMILY, nullptr, ""},
    {WARNING, "GCC_WARN_NON_VIRTUAL_DESTRUCTOR", "NO", "non-virtual-dtor",
     "", CXX_FAMILY, nullptr, ""},
    {WARNING, "GCC_WARN_HIDDEN_VIRTUAL_FUNCTIONS", "NO",
     "overloaded-virtual", "", CXX_FAMILY, nullptr, ""},
    {WARNING, "CLANG_WARN__EXIT_TIME_DESTRUCTORS", "NO",
     "exit-time-destructors", "", CXX_FAMILY, nullptr, ""},
    {BOOL, "CLANG_WARN__ARC_BRIDGE_CAST_NONARC", "YES", "",
     "-Wno-arc-bridge-casts-disallowed-in-nonarc", OBJC_FAMILY, nullptr, ""},
    {BOOL, "CLANG_WARN__DUPLICATE_METHOD_MATCH", "NO",
     "-Wduplicate-method-match", "", OBJC_FAMILY, nullptr, ""},
    {BOOL, "GCC_WARN_TYPECHECK_CALLS_TO_PRINTF", "YES", "", "-Wno-format",
     ALL, nullptr, ""},
    {WARNING, "GCC_WARN_INITIALIZER_NOT_FULLY_BRACKETED", "NO",
     "missing-braces", "", ALL, nullptr, ""},
    {WARNING, "GCC_WARN_MISSING_PARENTHESES", "YES", "parentheses", "", ALL,
     nullptr, ""},
    {WARNING, "GCC_WARN_CHECK_SWITCH_STATEMENTS", "YES", "switch", "", ALL,
     nullptr, ""},
    {BOOL, "CLANG_WARN_COMPLETION_HANDLER_MISUSE", "NO",
     "-Wcompletion-handler", "", ALL, nullptr, ""},
    {WARNING, "GCC_WARN_UNUSED_FUNCTION", "NO", "unused-function", "", ALL,
     nullptr, ""},
    {WARNING, "GCC_WARN_UNUSED_LABEL", "NO", "unused-label", "", ALL,
     nullptr, ""},
    {WARNING, "GCC_WARN_UNUSED_PARAMETER", "NO", "unused-parameter", "", ALL,
     nullptr, ""},
    {WARNING, "GCC_WARN_UNUSED_VARIABLE", "NO", "unused-variable", "", ALL,
     nullptr, ""},
    {WARNING, "GCC_WARN_UNUSED_VALUE", "YES", "unused-value", "", ALL,
     nullptr, ""},
    {WARNING, "CLANG_WARN_EMPTY_BODY", SecurityWarnings, "empty-body", "",
     ALL, nullptr, ""},
    {CHOICE, "GCC_WARN_UNINITIALIZED_AUTOS", "NO",
     "NO:-Wno-uninitialized|YES:-Wuninitialized|"
     "YES_AGGRESSIVE:-Wuninitialized -Wconditional-uninitialized",
     "", ALL, nullptr, ""},
    {WARNING, "GCC_WARN_UNKNOWN_PRAGMAS", "NO", "unknown-pragmas", "", ALL,
     nullptr, ""},
    {BOOL, "GCC_WARN_INHIBIT_ALL_WARNINGS", "$(SUPPRESS_WARNINGS)", "-w", "",
     ALL, nullptr, ""},
    {BOOL, "GCC_WARN_PEDANTIC", "NO", "-pedantic", "", ALL, nullptr, ""},
    {WARNING, "GCC_WARN_SHADOW", SecurityWarnings, "shadow", "", ALL,
     nullptr, ""},
    {WARNING, "GCC_WARN_FOUR_CHARACTER_CONSTANTS", "NO",
     "four-char-constants", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION", "NO",
     "conversion", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_CONSTANT_CONVERSION", DefaultConversion,
     "constant-conversion", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_INT_CONVERSION", DefaultConversion,
     "int-conversion", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_BOOL_CONVERSION", DefaultConversion,
     "bool-conversion", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_ENUM_CONVERSION", DefaultConversion,
     "enum-conversion", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_FLOAT_CONVERSION", DefaultConversion,
     "float-conversion", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_NON_LITERAL_NULL_CONVERSION",
     DefaultConversion, "non-literal-null-conversion", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_OBJC_LITERAL_CONVERSION",
     DefaultConversion, "objc-literal-conversion", "", ALL, nullptr, ""},
    {WARNING_IS_DEFAULT, "CLANG_WARN_MISSING_NOESCAPE", "YES",
     "missing-noescape", "", ALL, nullptr, ""},
    {WARNING_IS_DEFAULT, "CLANG_WARN_PRAGMA_PACK", "YES", "pragma-pack", "",
     ALL, nullptr, ""},
    {BOOL, "CLANG_WARN_PRIVATE_MODULE", "YES", "", "-Wno-private-module",
     ALL, nullptr, ""},
    {WARNING_IS_DEFAULT, "CLANG_WARN_VEXING_PARSE", "YES", "vexing-parse",
     "", ALL, nullptr, ""},
    {WARNING_IS_DEFAULT, "CLANG_WARN_DELETE_NON_VIRTUAL_DTOR", "YES",
     "delete-non-virtual-dtor", "", ALL, nullptr, ""},
    {BOOL, "CLANG_WARN_ASSIGN_ENUM", "NO", "-Wassign-enum", "", ALL, nullptr,
     ""},
    {BOOL, "GCC_WARN_SIGN_COMPARE", "NO", "-Wsign-compare", "", ALL, nullptr,
     ""},
    // The default depends on the architecture (src/build/defaults.cpp).
    {WARNING_OR_ERROR, "GCC_WARN_64_TO_32_BIT_CONVERSION", "NO",
     "shorten-64-to-32", "", ALL, nullptr, ""},
    {WARNING, "GCC_WARN_ABOUT_POINTER_SIGNEDNESS", "YES", "pointer-sign", "",
     C | OBJC, nullptr, ""},
    {WARNING, "GCC_WARN_ABOUT_MISSING_NEWLINE", "NO", "newline-eof", "", ALL,
     nullptr, ""},
    {WARNING, "GCC_WARN_MULTIPLE_DEFINITION_TYPES_FOR_SELECTOR", "NO",
     "selector", "", OBJC_FAMILY, nullptr, ""},
    {WARNING, "GCC_WARN_STRICT_SELECTOR_MATCH", "NO",
     "strict-selector-match", "", OBJC_FAMILY, nullptr, ""},
    {WARNING, "GCC_WARN_UNDECLARED_SELECTOR", "NO", "undeclared-selector",
     "", OBJC_FAMILY, nullptr, ""},
    {WARNING, "CLANG_WARN_DEPRECATED_OBJC_IMPLEMENTATIONS", "NO",
     "deprecated-implementations", "", OBJC_FAMILY, nullptr, ""},
    {WARNING, "CLANG_WARN_CXX0X_EXTENSIONS", "NO", "c++11-extensions", "",
     CXX_FAMILY, nullptr, ""},
    {BOOL, "CLANG_WARN_ATOMIC_IMPLICIT_SEQ_CST", "NO",
     "-Watomic-implicit-seq-cst", "", ALL & ~ASSEMBLER, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_IMPLICIT_FALLTHROUGH", "NO",
     "implicit-fallthrough", "", ALL, nullptr, ""},

    {CHOICE, "CLANG_TRIVIAL_AUTO_VAR_INIT", AutoVarInit,
     "zero:-ftrivial-auto-var-init=zero|"
     "pattern:-ftrivial-auto-var-init=pattern|"
     "uninitialized:-ftrivial-auto-var-init=uninitialized",
     "", ALL & ~ASSEMBLER, nullptr, ""},
    {LIST, "GCC_PREPROCESSOR_DEFINITIONS", "", "-D$", "", ALL, nullptr, ""},
    {LIST, "GCC_PRODUCT_TYPE_PREPROCESSOR_DEFINITIONS", "", "-D$", "", ALL,
     nullptr, ""},
    {BOOL, "ENABLE_NS_ASSERTIONS", "YES", "", "-DNS_BLOCK_ASSERTIONS=1",
     OBJC_FAMILY, nullptr, ""},
    {BOOL, "ENABLE_STRICT_OBJC_MSGSEND", "NO",
     "-DOBJC_OLD_DISPATCH_PROTOTYPES=0", "-DOBJC_OLD_DISPATCH_PROTOTYPES=1",
     OBJC_FAMILY, nullptr, ""},
    {CHOICE, "SDKROOT", "", "*:-isysroot $", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_XNU_TYPED_ALLOCATORS", "DEFAULT",
     "xnu-typed-allocators", "", ALL, nullptr, ""},
    {BOOL, "ENABLE_APPLE_KEXT_CODE_GENERATION", "NO", "-fapple-kext", "",
     CXX_FAMILY, nullptr, ""},
    {BOOL, "GCC_ENABLE_EXCEPTIONS", "NO", "-fexceptions", "", ALL, nullptr,
     ""},
    {BOOL, "GCC_ENABLE_OBJC_EXCEPTIONS", "YES", "", "-fno-objc-exceptions",
     OBJC_FAMILY, nullptr, ""},
    {BOOL, "CLANG_ENABLE_OBJC_ARC_EXCEPTIONS", "NO", "-fobjc-arc-exceptions",
     "", OBJC_FAMILY, nullptr, ""},
    {BOOL, "GCC_CW_ASM_SYNTAX", "YES", "-fasm-blocks", "", ALL, isX86, ""},
    {BOOL, "GCC_UNROLL_LOOPS", "NO", "-funroll-loops", "", ALL, nullptr, ""},
    {BOOL, "GCC_FAST_MATH", "NO", "-ffast-math", "", ALL, isNotFast, ""},
    {BOOL, "GCC_STRICT_ALIASING", "YES", "-fstrict-aliasing",
     "-fno-strict-aliasing", ALL, nullptr, ""},
    {BOOL, "GCC_INSTRUMENT_PROGRAM_FLOW_ARCS", "NO", "-fprofile-arcs", "",
     ALL, nullptr, "-fprofile-arcs"},
    {BOOL, "GCC_GENERATE_TEST_COVERAGE_FILES", "NO", "-ftest-coverage", "",
     ALL, nullptr, "-ftest-coverage"},
    {WARNING, "GCC_WARN_ALLOW_INCOMPLETE_PROTOCOL", "YES", "protocol", "",
     OBJC_FAMILY, nullptr, ""},
    {WARNING, "GCC_WARN_ABOUT_DEPRECATED_FUNCTIONS", "YES",
     "deprecated-declarations", "", ALL, nullptr, ""},
    {WARNING, "GCC_WARN_ABOUT_INVALID_OFFSETOF_MACRO", "YES",
     "invalid-offsetof", "", CXX_FAMILY, nullptr, ""},
    {CHOICE, "GCC_DEBUG_INFORMATION_FORMAT", "$(DEBUG_INFORMATION_FORMAT)",
     "dwarf:-g|dwarf-with-dsym:-g", "", ALL, hasDebugInfo, ""},
    {CHOICE, "GCC_DEBUG_INFORMATION_VERSION", "$(DEBUG_INFORMATION_VERSION)",
     "dwarf4:-gdwarf-4|dwarf5:-gdwarf-5", "", ALL, hasDebugFormat, ""},
    {CHOICE, "CLANG_DEBUG_INFORMATION_LEVEL", "",
     "line-tables-only:-gline-tables-only", "", ALL, hasDebugInfo, ""},
    {CHOICE, "CLANG_X86_VECTOR_INSTRUCTIONS", VectorInstructions,
     "default:|avx512:-march=skylake-avx512|*:-m$", "", ALL, isX86,
     ""},
    {BOOL, "GCC_SYMBOLS_PRIVATE_EXTERN", "NO", "-fvisibility=hidden", "",
     ALL, nullptr, ""},
    {BOOL, "GCC_INLINES_ARE_PRIVATE_EXTERN", "NO",
     "-fvisibility-inlines-hidden", "", CXX_FAMILY, nullptr, ""},
    {BOOL, "GCC_THREADSAFE_STATICS", "YES", "", "-fno-threadsafe-statics",
     CXX_FAMILY, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_IMPLICIT_SIGN_CONVERSION", "NO",
     "sign-conversion", "", ALL, nullptr, ""},
    {WARNING, "CLANG_WARN_INFINITE_RECURSION", "NO", "infinite-recursion",
     "", ALL, nullptr, ""},
    {WARNING, "CLANG_WARN_SUSPICIOUS_MOVE", "NO", "move", "", CXX_FAMILY,
     nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_COMMA", "NO", "comma", "", ALL, nullptr,
     ""},
    {WARNING_OR_ERROR, "CLANG_WARN_BLOCK_CAPTURE_AUTORELEASING", "NO",
     "block-capture-autoreleasing", "", ALL, nullptr, ""},
    {WARNING_OR_ERROR, "CLANG_WARN_STRICT_PROTOTYPES", "NO",
     "strict-prototypes", "", ALL, nullptr, ""},
    {WARNING, "CLANG_WARN_RANGE_LOOP_ANALYSIS", "NO", "range-loop-analysis",
     "", CXX_FAMILY, nullptr, ""},
    {WARNING, "CLANG_WARN_SEMICOLON_BEFORE_METHOD_BODY", "NO",
     "semicolon-before-method-body", "", ALL, nullptr, ""},
    {CHOICE, "CLANG_WARN_UNGUARDED_AVAILABILITY", "YES",
     "NO:-Wno-unguarded-availability|YES_AGGRESSIVE:-Wunguarded-availability",
     "", ALL, nullptr, ""},

    // The SDKs of the simulators set OBJC_ABI_VERSION and
    // GCC_OBJC_LEGACY_DISPATCH.
    {CHOICE, "GCC_OBJC_ABI_VERSION", "$(OBJC_ABI_VERSION)",
     "*:-fobjc-abi-version=$", "", OBJC_FAMILY, nullptr, ""},
    {BOOL, "GCC_OBJC_LEGACY_DISPATCH", "NO", "-fobjc-legacy-dispatch", "",
     OBJC_FAMILY, nullptr, ""},

    // Profiles and sanitizers.
    {BOOL, "CLANG_INSTRUMENT_FOR_OPTIMIZATION_PROFILING", "NO",
     "-fprofile-instr-generate", "", ALL, nullptr,
     "-fprofile-instr-generate"},
    {BOOL, "CLANG_USE_OPTIMIZATION_PROFILE", "NO",
     "-fprofile-instr-use=$(CLANG_OPTIMIZATION_PROFILE_FILE:default="
     "$(SRCROOT)/OptimizationProfiles/$(PROJECT_NAME).profdata)",
     "", ALL, canUseProfile, ""},
    {BOOL, "CLANG_COVERAGE_MAPPING", "NO",
     "-fprofile-instr-generate -fcoverage-mapping", "", ALL, hasCoverage,
     "-fprofile-instr-generate"},
    {BOOL, "CLANG_ADDRESS_SANITIZER", "$(ENABLE_ADDRESS_SANITIZER)",
     "-fsanitize=address", "", ALL, nullptr, "-fsanitize=address"},
    {BOOL, "CLANG_ADDRESS_SANITIZER_CONTAINER_OVERFLOW", "NO", "",
     "-D__SANITIZER_DISABLE_CONTAINER_OVERFLOW__", ALL, usesASanSinceSDK27,
     ""},
    {BOOL, "CLANG_ADDRESS_SANITIZER_CONTAINER_OVERFLOW", "NO", "",
     "-D_LIBCPP_HAS_NO_ASAN -D_LIBCPP_HAS_ASAN=0", ALL, usesASanBeforeSDK27,
     ""},
    {BOOL, "CLANG_ADDRESS_SANITIZER_USE_AFTER_SCOPE", "NO",
     "-fsanitize-address-use-after-scope", "", ALL, usesASan, ""},
    {BOOL, "CLANG_ADDRESS_SANITIZER_ALLOW_ERROR_RECOVERY",
     "$(ENABLE_ADDRESS_SANITIZER_ALLOW_ERROR_RECOVERY)",
     "-fsanitize-recover=address", "", ALL, usesASan, ""},
    {BOOL, "ENABLE_SYSTEM_SANITIZERS", "NO", "-fsanitize-stable-abi", "",
     ALL, usesASan, "-fsanitize-stable-abi"},
    {BOOL, "CLANG_LIBFUZZER", "$(ENABLE_LIBFUZZER)",
     "-fsanitize=fuzzer -fno-sanitize-coverage=pc-table", "", ALL, nullptr,
     "-fsanitize=fuzzer"},
    {BOOL, "CLANG_SANITIZER_COVERAGE", "$(ENABLE_SANITIZER_COVERAGE)",
     "-fsanitize=fuzzer-no-link -fno-sanitize-coverage=pc-table", "", ALL,
     hasNoFuzzer,
     "-fsanitize=fuzzer-no-link -fno-sanitize-coverage=pc-table"},
    {BOOL, "CLANG_UNDEFINED_BEHAVIOR_SANITIZER",
     "$(ENABLE_UNDEFINED_BEHAVIOR_SANITIZER)",
     "-fsanitize=undefined "
     "-fno-sanitize=enum,return,float-divide-by-zero,function,vptr",
     "", ALL, nullptr, "-fsanitize=undefined"},
    {BOOL, "CLANG_UNDEFINED_BEHAVIOR_SANITIZER_INTEGER", "NO",
     "-fsanitize=integer", "", ALL, usesUBSan, ""},
    {BOOL, "CLANG_UNDEFINED_BEHAVIOR_SANITIZER_NULLABILITY", "NO",
     "-fsanitize=nullability", "", ALL, usesUBSan, ""},
    {BOOL, "CLANG_UNDEFINED_BEHAVIOR_SANITIZER_TRAP_ON_SECURITY_ISSUES",
     "NO", SecurityTraps, "", ALL, nullptr, ""},
    {BOOL, "CLANG_UNDEFINED_BEHAVIOR_SANITIZER_TRAP_ON_SECURITY_ISSUES_OPT",
     "YES", "-fsanitize=object-size -fsanitize-trap=object-size", "", ALL,
     trapsObjectSize, ""},
    {CHOICE, "CLANG_ENABLE_C_TYPED_ALLOCATOR_SUPPORT", TypedAllocation,
     "YES:-ftyped-memory-operations|NO:-fno-typed-memory-operations", "",
     ALL, nullptr, ""},
    {CHOICE, "CLANG_ENABLE_CPLUSPLUS_TYPED_ALLOCATOR_SUPPORT",
     TypedAllocation, TypedAllocators, "", ALL, nullptr,
     TypedAllocatorsLinker},
    {CHOICE, "CLANG_OMIT_FRAME_POINTERS", "",
     "YES:-fomit-frame-pointer|NO:-fno-omit-frame-pointer", "", ALL, nullptr,
     ""},
    {BOOL, "CLANG_THREAD_SANITIZER", "$(ENABLE_THREAD_SANITIZER)",
     "-fsanitize=thread", "", ALL, nullptr, ""},
};

bool isExecutable(const settings::Table &table) {
  return table.get("MACH_O_TYPE") == "mh_execute";
}

bool isDylib(const settings::Table &table) {
  return table.get("MACH_O_TYPE") == "mh_dylib";
}

bool isNoObject(const settings::Table &table) {
  return table.get("MACH_O_TYPE") != "mh_object";
}

bool isObject(const settings::Table &table) { return !isNoObject(table); }

bool hasClientName(const settings::Table &table) {
  return isExecutable(table) || table.get("MACH_O_TYPE") == "mh_bundle";
}

bool isUnoptimized(const settings::Table &table) {
  return getOptimizationLevel(table) == "0";
}

// Whether a mergeable library is built for debugging, and so only gets a
// hook instead of the data for merging it.
bool isDebugMergeableLibrary(const settings::Table &table) {
  return table.isYes("MERGEABLE_LIBRARY") && isDylib(table) &&
         (isUnoptimized(table) ||
          table.get("SWIFT_OPTIMIZATION_LEVEL") == "-Onone");
}

// Whether MERGEABLE_LIBRARY alone asks for the data.
bool needsMergeableData(const settings::Table &table) {
  return table.isYes("MERGEABLE_LIBRARY") && isDylib(table) &&
         !isDebugMergeableLibrary(table) &&
         !table.isYes(table.isDefined("LD_MAKE_MERGEABLE")
                          ? "LD_MAKE_MERGEABLE"
                          : "MAKE_MERGEABLE");
}

bool isInstrumented(const settings::Table &table) {
  return usesASan(table) || usesUBSan(table) ||
         table.isYes("ENABLE_THREAD_SANITIZER") ||
         table.isYes("ENABLE_SANITIZER_COVERAGE") ||
         table.isYes("CLANG_COVERAGE_MAPPING");
}

bool isInstalled(const settings::Table &table) {
  return table.isYes("DEPLOYMENT_POSTPROCESSING") &&
         !table.isYes("SKIP_INSTALL") && !table.get("INSTALL_PATH").empty();
}

// The options of the link before and after the search paths, measured like
// those of the compiler.
const Option LinkOptionsBeforePaths[] = {
    {CHOICE, "MACH_O_TYPE", "",
     "mh_dylib:-dynamiclib|mh_bundle:-bundle|mh_object:-r", "", ALL, nullptr,
     ""},
    {CHOICE, "SDKROOT", "", "*:-isysroot $", "", ALL, nullptr, ""},
    {FORMAT, "GCC_OPTIMIZATION_LEVEL", "s", "-O$", "", ALL, nullptr, ""},
    {BOOL, "LD_SUPPRESS_WARNINGS", "$(SUPPRESS_WARNINGS)", "-w", "", ALL,
     nullptr, ""},
    {BOOL, "LD_WARN_UNUSED_DYLIBS", "NO", "-Xlinker -warn_unused_dylibs", "",
     ALL, nullptr, ""},
    {BOOL, "LD_WARN_DUPLICATE_LIBRARIES", "NO",
     "-Xlinker -warn_duplicate_libraries",
     "-Xlinker -no_warn_duplicate_libraries", ALL, nullptr, ""},
};

const Option LinkOptionsAfterPaths[] = {
    {FORMAT, "",
     "$(OBJECT_FILE_DIR)-$(CURRENT_VARIANT)/$(CURRENT_ARCH)/"
     "$(PRODUCT_NAME).LinkFileList",
     "-filelist $", "", ALL, nullptr, ""},
    {BOOL, "LINKER_DISPLAYS_MANGLED_NAMES", "NO", "-Xlinker --no-demangle",
     "", ALL, nullptr, ""},
    {CHOICE, "INIT_ROUTINE", "", "*:-init $", "", ALL, nullptr, ""},
    {BOOL, "LD_EXPORT_SYMBOLS", "YES", "", "-Xlinker -no_exported_symbols",
     ALL, nullptr, ""},
    {CHOICE, "EXPORTED_SYMBOLS_FILE", "", "*:-exported_symbols_list $", "",
     ALL, nullptr, ""},
    {CHOICE, "UNEXPORTED_SYMBOLS_FILE", "", "*:-unexported_symbols_list $",
     "", ALL, nullptr, ""},
    {LIST, "REEXPORTED_LIBRARY_NAMES", "", "-Xlinker -reexport-l$", "", ALL,
     nullptr, ""},
    {LIST, "REEXPORTED_LIBRARY_PATHS", "",
     "-Xlinker -reexport_library -Xlinker $", "", ALL, nullptr, ""},
    {LIST, "REEXPORTED_FRAMEWORK_NAMES", "",
     "-Xlinker -reexport_framework -Xlinker $", "", ALL, nullptr, ""},
    {BOOL, "LD_NO_PIE", "NO", "-Xlinker -no_pie", "", ALL, nullptr, ""},
    {CHOICE, "LD_DYLIB_INSTALL_NAME", "", "*:-install_name $", "", ALL,
     isDylib, ""},
    {LIST, "LD_RUNPATH_SEARCH_PATHS", "", "-Xlinker -rpath -Xlinker $", "",
     ALL, nullptr, ""},
    {BOOL, "LD_GENERATE_MAP_FILE", "NO",
     "-Xlinker -map -Xlinker $(LD_MAP_FILE_PATH)", "", ALL, nullptr, ""},
    {BOOL, "LINK_WITH_STANDARD_LIBRARIES", "YES", "", "-nostdlib", ALL,
     nullptr, ""},
    {BOOL, "KEEP_PRIVATE_EXTERNS", "NO", "-keep_private_externs", "", ALL,
     nullptr, ""},
    {BOOL, "DEAD_CODE_STRIPPING", "NO", "-Xlinker -dead_strip", "", ALL,
     isNoObject, ""},
    {CHOICE, "BUNDLE_LOADER", "", "*:-bundle_loader $", "", ALL, nullptr,
     ""},
    {CHOICE, "ORDER_FILE", "", "*:-Xlinker -order_file -Xlinker $", "", ALL,
     nullptr, ""},
    {CHOICE, "LD_LTO_OBJECT_FILE",
     "$(PER_ARCH_OBJECT_FILE_DIR)/$(PRODUCT_NAME)_lto.o",
     "*:-Xlinker -object_path_lto -Xlinker $", "", ALL, hasDebugInfo, ""},
    {BOOL, "LD_EXPORT_GLOBAL_SYMBOLS", "NO", "-rdynamic", "", ALL, nullptr,
     ""},
    {BOOL, "LD_DONT_RUN_DEDUPLICATION", "YES", "-Xlinker -no_deduplicate",
     "", ALL, isUnoptimized, ""},
    {CHOICE, "LD_OBJC_ABI_VERSION", "$(OBJC_ABI_VERSION)",
     "*:-Xlinker -objc_abi_version -Xlinker $", "", ALL, nullptr, ""},
    {BOOL, "LD_THREAD_SANITIZER", "$(ENABLE_THREAD_SANITIZER)",
     "-fsanitize=thread", "", ALL, nullptr, ""},
    {BOOL, "LD_DEBUG_VARIANT", "YES", "-Xlinker -debug_variant", "", ALL,
     isInstrumented, ""},
    {CHOICE, "LD_FINAL_OUTPUT_FILE", "$(INSTALL_PATH)/$(EXECUTABLE_PATH)",
     "*:-Xlinker -final_output -Xlinker $", "", ALL, isInstalled, ""},
    {CHOICE, "LD_DEPENDENCY_INFO_FILE", "",
     "*:-Xlinker -dependency_info -Xlinker $", "", ALL, nullptr, ""},
    {LIST, "LD_DYLIB_ALLOWABLE_CLIENTS", "",
     "-Xlinker -allowable_client -Xlinker $", "", ALL, nullptr, ""},
    {BOOL, "LD_MAKE_MERGEABLE", "$(MAKE_MERGEABLE)",
     "-Xlinker -make_mergeable", "", ALL, nullptr, ""},
    {BOOL, "", "YES", "-Xlinker -make_mergeable", "", ALL,
     needsMergeableData, ""},
    {BOOL, "", "YES", "-Xlinker -add_mergeable_debug_hook", "", ALL,
     isDebugMergeableLibrary, ""},
    {CHOICE, "LD_SHARED_CACHE_ELIGIBLE", "",
     "NO:-Xlinker -not_for_dyld_shared_cache "
     "-Xlinker -no_shared_cache_eligible",
     "", ALL, nullptr, ""},
    {CHOICE, "LD_ENTRY_POINT", "", "*:-e $", "", ALL, isExecutable, ""},
    {LIST, "LD_ENVIRONMENT", "", "-Xlinker -dyld_env -Xlinker $", "", ALL,
     isExecutable, ""},
    {CHOICE, "LD_CLIENT_NAME", "", "*:-Xlinker -client_name -Xlinker $", "",
     ALL, hasClientName, ""},
};

// Behind the options of the compiler that apply to the link.
const Option OtherLinkOptions[] = {
    {LIST, "", "$(LD_FLAGS) $(SECTORDER_FLAGS) $(OTHER_LDFLAGS) "
     "$(OTHER_LDFLAGS_$(CURRENT_VARIANT)) $(OTHER_LDFLAGS_$(CURRENT_ARCH)) "
     "$(OTHER_LDFLAGS_$(CURRENT_VARIANT)_$(CURRENT_ARCH)) "
     "$(PRODUCT_SPECIFIC_LDFLAGS)", "$", "", ALL, isNoObject, ""},
    {LIST, "OTHER_LDRFLAGS", "$(OTHER_LDFLAGS)", "$", "", ALL, isObject, ""},
    {CHOICE, "ALTERNATE_LINKER", "", "*:-fuse-ld=$", "", ALL, nullptr, ""},
};

// The options of libtool behind the search paths.
const Option ArchiveOptions[] = {
    {FORMAT, "",
     "$(OBJECT_FILE_DIR)-$(CURRENT_VARIANT)/$(CURRENT_ARCH)/"
     "$(PRODUCT_NAME).LinkFileList",
     "-filelist $", "", ALL, nullptr, ""},
    {LIST, "", "$(OTHER_LIBTOOLFLAGS) $(OTHER_LIBTOOLFLAGS_$(CURRENT_VARIANT)) "
     "$(OTHER_LIBTOOLFLAGS_$(CURRENT_ARCH)) "
     "$(OTHER_LIBTOOLFLAGS_$(CURRENT_VARIANT)_$(CURRENT_ARCH)) "
     "$(PRODUCT_SPECIFIC_LIBTOOLFLAGS)", "$", "", ALL, nullptr, ""},
    {CHOICE, "EXPORTED_SYMBOLS_FILE", "", "*:-exported_symbols_list $", "",
     ALL, nullptr, ""},
    {CHOICE, "UNEXPORTED_SYMBOLS_FILE", "", "*:-unexported_symbols_list $",
     "", ALL, nullptr, ""},
    {CHOICE, "LIBTOOL_DEPENDENCY_INFO_FILE",
     "$(OBJECT_FILE_DIR_$(CURRENT_VARIANT))/$(CURRENT_ARCH)/"
     "$(PRODUCT_NAME)_libtool_dependency_info.dat",
     "*:-dependency_info $", "", ALL, nullptr, ""},
};

// "debug" for -O0 and, with enhanced security or bounds-safe buffers,
// "fast" for the other levels.
std::string getDefaultHardening(const settings::Table &table) {
  if (getOptimizationLevel(table) == "0")
    return "debug";

  return usesEnhancedSecurity(table) ||
                 table.isYes("ENABLE_CPLUSPLUS_BOUNDS_SAFE_BUFFERS")
             ? "fast"
             : "";
}

std::string getDefaultVectorInstructions(const settings::Table &table) {
  if (table.isYes("GCC_ENABLE_SSE42_EXTENSIONS"))
    return "sse4.2";

  if (table.isYes("GCC_ENABLE_SSE41_EXTENSIONS"))
    return "sse4.1";

  if (table.isYes("GCC_ENABLE_SUPPLEMENTAL_SSE3_INSTRUCTIONS"))
    return "ssse3";

  return table.isYes("GCC_ENABLE_SSE3_EXTENSIONS") ? "sse3" : "default";
}

std::string getDefault(const Option &option, const settings::Table &table) {
  if (option.value == UnsafeBuffers)
    return table.isYes("ENABLE_CPLUSPLUS_BOUNDS_SAFE_BUFFERS") ? "YES_ERROR"
                                                               : "";

  if (option.value == Hardening)
    return getDefaultHardening(table);

  if (option.value == VectorInstructions)
    return getDefaultVectorInstructions(table);

  if (option.value == TypedAllocation)
    return usesEnhancedSecurity(table) ? "YES" : "";

  if (option.value == AutoVarInit) {
    const bool zero = table.isDefined("CLANG_ENABLE_STACK_ZERO_INIT")
                          ? table.isYes("CLANG_ENABLE_STACK_ZERO_INIT")
                          : usesEnhancedSecurity(table);
    return zero ? "zero" : "";
  }

  return table.expand(option.value);
}

std::string getValue(const Option &option, const settings::Table &table) {
  return table.isDefined(option.setting) ? table.get(option.setting)
                                         : getDefault(option, table);
}

// Adds the arguments of a text that separates them by spaces, with 'value'
// for '$' and the references in them expanded.
void addArguments(const std::string &text, const std::string &value,
                  const settings::Table &table,
                  std::vector<std::string> &flags) {
  size_t pos = 0;

  while (pos < text.size()) {
    const size_t end = std::min(text.find(' ', pos), text.size());
    std::string argument = text.substr(pos, end - pos);
    const size_t dollar = argument.find('$');

    if (dollar != std::string::npos) {
      if (argument.compare(dollar, 2, "$(") == 0)
        argument = table.expand(argument);
      else
        argument.replace(dollar, 1, value);
    }

    flags.push_back(argument);
    pos = end + 1;
  }
}

// The arguments for a value in a list as in Option::yes of CHOICE.
std::string findChoice(const std::string &choices, const std::string &value) {
  size_t pos = 0;

  while (pos < choices.size()) {
    const size_t end = std::min(choices.find('|', pos), choices.size());
    const size_t colon = choices.find(':', pos);
    const std::string name = choices.substr(pos, colon - pos);

    if (name == value || (name == "*" && !value.empty()))
      return choices.substr(colon + 1, end - colon - 1);

    pos = end + 1;
  }

  return std::string();
}

void addOption(const Option &option, const settings::Table &table,
               std::vector<std::string> &flags) {
  const std::string value = getValue(option, table);
  const bool yes = settings::isYes(value);
  const std::string name = option.yes;

  switch (option.kind) {
  case BOOL:
    addArguments(yes ? option.yes : option.no, value, table, flags);
    break;

  case WARNING:
    flags.push_back((yes ? "-W" : "-Wno-") + name);
    break;

  case WARNING_OR_ERROR:
  case WARNING_IS_DEFAULT:
    if (value == "YES" && option.kind == WARNING_OR_ERROR)
      flags.push_back("-W" + name);
    else if (value == "NO")
      flags.push_back("-Wno-" + name);
    else if (value == "YES_ERROR")
      flags.push_back("-Werror=" + name);
    break;

  case CHOICE:
    addArguments(findChoice(option.yes, value), value, table, flags);
    break;

  case FORMAT:
    addArguments(option.yes, value, table, flags);
    break;

  case LIST:
    for (const std::string &item :
         table.isDefined(option.setting)
             ? table.getList(option.setting)
             : settings::expandLists(table, option.value))
      addArguments(option.yes, item, table, flags);
    break;
  }
}

bool applies(const Option &option, unsigned languages,
             const settings::Table &table) {
  return (option.languages & languages) &&
         (!option.condition || option.condition(table));
}

template <size_t count>
void addOptions(const Option (&options)[count], const settings::Table &table,
                std::vector<std::string> &flags) {
  for (const Option &option : options) {
    if (applies(option, ALL, table))
      addOption(option, table, flags);
  }
}

bool startsWith(const std::string &text, const char *prefix) {
  return text.compare(0, strlen(prefix), prefix) == 0;
}

// Diagnostics options and others that do not change a precompiled header.
// 'operands' is the number of arguments after it that belong to it.
bool isOutsideOfResponseFile(const std::string &argument, size_t &operands) {
  static const char *const Names[] = {
      "-w", "-v", "-H", "-M", "-save-temps", "-flto", "-fcolor-diagnostics",
      "-fno-color-diagnostics", "-fstrict-aliasing", "-fno-strict-aliasing",
      "-fdiagnostics-show-note-include-stack",
      "-fno-diagnostics-show-note-include-stack",
      "-fdiagnostics-show-option", "-fno-caret-diagnostics"};
  static const char *const Prefixes[] = {
      "-W", "-fmessage-length=", "-fmacro-backtrace-limit=",
      "-fdiagnostics-format=", "-fmodules-prune-interval=",
      "-fmodules-prune-after=", "-fbuild-session-file=",
      "-fmodules-validate-once-per-build-session"};
  operands = 0;

  for (const char *name : {"-target", "-isysroot", "-include",
                           "-index-store-path"}) {
    if (argument == name) {
      operands = 1;
      return true;
    }
  }

  for (const char *name : Names) {
    if (argument == name)
      return true;
  }

  for (const char *prefix : Prefixes) {
    if (startsWith(argument, prefix))
      return true;
  }

  return false;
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
  return table.isDefined("GCC_OPTIMIZATION_LEVEL")
             ? table.get("GCC_OPTIMIZATION_LEVEL")
             : "s";
}

std::vector<std::string> getCompilerOptions(const settings::Table &table,
                                            Language language) {
  std::vector<std::string> flags;

  for (const Option &option : Options) {
    if (applies(option, 1u << language, table))
      addOption(option, table, flags);
  }

  return flags;
}

std::vector<std::string> getLinkOptions(const settings::Table &table,
                                        LinkPart part) {
  std::vector<std::string> flags;

  switch (part) {
  case LINK_BEFORE_PATHS:
    addOptions(LinkOptionsBeforePaths, table, flags);
    break;
  case LINK_AFTER_PATHS:
    addOptions(LinkOptionsAfterPaths, table, flags);
    break;
  case LINK_OTHER:
    addOptions(OtherLinkOptions, table, flags);
    break;
  case LINK_ARCHIVE:
    addOptions(ArchiveOptions, table, flags);
    break;
  }

  return flags;
}

std::vector<std::string>
getLinkerDriverOptions(const settings::Table &table,
                       const std::vector<Language> &languages, bool swift) {
  std::vector<std::string> flags;
  unsigned mask = 0;

  for (Language language : languages)
    mask |= 1u << language;

  for (const Option &option : Options) {
    // What applies to every language also applies to Swift, which has no
    // bit of its own.
    const unsigned languageMask =
        swift && option.languages == ALL ? unsigned(ALL) : mask;

    if (!*option.linker || !applies(option, languageMask, table))
      continue;

    const std::string value = getValue(option, table);

    if (option.kind == CHOICE)
      addArguments(findChoice(option.linker, value), value, table, flags);
    else if (settings::isYes(value))
      addArguments(option.linker, value, table, flags);
  }

  // Two settings ask for it, and Xcode passes it once.
  const auto profile =
      std::find(flags.begin(), flags.end(), "-fprofile-instr-generate");

  if (profile != flags.end())
    flags.erase(std::remove(profile + 1, flags.end(), *profile), flags.end());

  return flags;
}

std::vector<std::string>
sortCompilerArguments(const std::vector<std::string> &arguments) {
  std::vector<std::string> outside;
  std::vector<std::string> inside;

  for (size_t i = 0; i < arguments.size(); ++i) {
    size_t operands = 0;
    std::vector<std::string> &to =
        isOutsideOfResponseFile(arguments[i], operands) ? outside : inside;
    to.push_back(arguments[i]);

    while (operands-- && i + 1 < arguments.size())
      to.push_back(arguments[++i]);
  }

  outside.insert(outside.end(), inside.begin(), inside.end());
  return outside;
}

} // namespace plan
