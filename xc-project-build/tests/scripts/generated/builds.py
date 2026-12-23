# Phase "build": the steps of builds with random settings.
#
# A case is one target: its type, sources, settings of the project (in the
# .xcconfig of the target) and of the target, and per-file flags. The steps
# of Apple's build log are compared with those of -dry-run.

import copy
import importlib.util
import json
import os
import random
import re

from generated.project import (Project, new_directory, read, run_apple,
                               run_ours, write)

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location(
    "oracle_compare", os.path.join(os.path.dirname(HERE),
                                   "oracle-compare.py"))
oracle = importlib.util.module_from_spec(spec)
spec.loader.exec_module(oracle)

FLAGS = """
CLANG_ALLOW_NON_MODULAR_INCLUDES_IN_FRAMEWORK_MODULES CLANG_ENABLE_OBJC_ARC
CLANG_ENABLE_OBJC_WEAK CLANG_LINK_OBJC_RUNTIME CLANG_ENABLE_MODULES
CLANG_ENABLE_MODULE_DEBUGGING CLANG_MODULE_LSV CLANG_MODULES_AUTOLINK
CLANG_DISABLE_CXX_MODULES CLANG_MODULES_DISABLE_PRIVATE_WARNING
CLANG_MODULES_VALIDATE_SYSTEM_HEADERS CLANG_ENABLE_APP_EXTENSION
APPLICATION_EXTENSION_API_ONLY GCC_CHAR_IS_UNSIGNED_CHAR
GCC_ENABLE_ASM_KEYWORD GCC_ENABLE_BUILTIN_FUNCTIONS GCC_ENABLE_TRIGRAPHS
GCC_ENABLE_CPP_EXCEPTIONS GCC_ENABLE_CPP_RTTI GCC_ENABLE_PASCAL_STRINGS
GCC_SHORT_ENUMS GCC_ENABLE_FLOATING_POINT_LIBRARY_CALLS
CLANG_ENABLE_CPP_STATIC_DESTRUCTORS GCC_GENERATE_DEBUGGING_SYMBOLS
GCC_NO_COMMON_BLOCKS GCC_REUSE_STRINGS GCC_DYNAMIC_NO_PIC
GCC_TREAT_WARNINGS_AS_ERRORS ENABLE_SECURITY_COMPILER_WARNINGS
GCC_ENABLE_KERNEL_DEVELOPMENT
GCC_TREAT_IMPLICIT_FUNCTION_DECLARATIONS_AS_ERRORS
GCC_TREAT_INCOMPATIBLE_POINTER_TYPE_WARNINGS_AS_ERRORS
CLANG_ENABLE_STACK_ZERO_INIT ENABLE_NS_ASSERTIONS ENABLE_STRICT_OBJC_MSGSEND
GCC_ENABLE_EXCEPTIONS GCC_ENABLE_OBJC_EXCEPTIONS
CLANG_ENABLE_OBJC_ARC_EXCEPTIONS GCC_CW_ASM_SYNTAX GCC_UNROLL_LOOPS
GCC_FAST_MATH GCC_STRICT_ALIASING GCC_INSTRUMENT_PROGRAM_FLOW_ARCS
GCC_GENERATE_TEST_COVERAGE_FILES GCC_ENABLE_SSE3_EXTENSIONS
GCC_ENABLE_SUPPLEMENTAL_SSE3_INSTRUCTIONS GCC_ENABLE_SSE41_EXTENSIONS
GCC_ENABLE_SSE42_EXTENSIONS GCC_SYMBOLS_PRIVATE_EXTERN
GCC_INLINES_ARE_PRIVATE_EXTERN GCC_THREADSAFE_STATICS GCC_OBJC_LEGACY_DISPATCH
ENABLE_ADDRESS_SANITIZER ENABLE_THREAD_SANITIZER
ENABLE_UNDEFINED_BEHAVIOR_SANITIZER CLANG_ENABLE_CODE_COVERAGE
CLANG_COVERAGE_MAPPING CLANG_INSTRUMENT_FOR_OPTIMIZATION_PROFILING
CLANG_ADDRESS_SANITIZER_CONTAINER_OVERFLOW
CLANG_ADDRESS_SANITIZER_USE_AFTER_SCOPE
CLANG_UNDEFINED_BEHAVIOR_SANITIZER_INTEGER
CLANG_UNDEFINED_BEHAVIOR_SANITIZER_NULLABILITY
CLANG_UNDEFINED_BEHAVIOR_SANITIZER_TRAP_ON_SECURITY_ISSUES
GCC_USE_STANDARD_INCLUDE_SEARCHING ENABLE_ENHANCED_SECURITY
ENABLE_CPLUSPLUS_BOUNDS_SAFE_BUFFERS ENABLE_C_BOUNDS_SAFETY
CLANG_ENABLE_BOUNDS_ATTRIBUTES ENABLE_POINTER_AUTHENTICATION DEFINES_MODULE
GCC_WARN_ABOUT_MISSING_FIELD_INITIALIZERS GCC_WARN_ABOUT_MISSING_PROTOTYPES
CLANG_WARN_DOCUMENTATION_COMMENTS
CLANG_WARN_FRAMEWORK_INCLUDE_PRIVATE_FROM_PUBLIC
CLANG_WARN_NULLABLE_TO_NONNULL_CONVERSION
CLANG_WARN_OBJC_IMPLICIT_ATOMIC_PROPERTIES
CLANG_WARN_OBJC_MISSING_PROPERTY_SYNTHESIS
CLANG_WARN_OBJC_EXPLICIT_OWNERSHIP_TYPE CLANG_WARN_OBJC_IMPLICIT_RETAIN_SELF
GCC_WARN_NON_VIRTUAL_DESTRUCTOR GCC_WARN_HIDDEN_VIRTUAL_FUNCTIONS
CLANG_WARN__EXIT_TIME_DESTRUCTORS CLANG_WARN__ARC_BRIDGE_CAST_NONARC
CLANG_WARN__DUPLICATE_METHOD_MATCH GCC_WARN_TYPECHECK_CALLS_TO_PRINTF
GCC_WARN_INITIALIZER_NOT_FULLY_BRACKETED GCC_WARN_MISSING_PARENTHESES
GCC_WARN_CHECK_SWITCH_STATEMENTS CLANG_WARN_COMPLETION_HANDLER_MISUSE
GCC_WARN_UNUSED_FUNCTION GCC_WARN_UNUSED_LABEL CLANG_WARN_EMPTY_BODY
GCC_WARN_UNKNOWN_PRAGMAS GCC_WARN_INHIBIT_ALL_WARNINGS SUPPRESS_WARNINGS
GCC_WARN_PEDANTIC GCC_WARN_SHADOW GCC_WARN_FOUR_CHARACTER_CONSTANTS
CLANG_WARN_PRIVATE_MODULE CLANG_WARN_ASSIGN_ENUM GCC_WARN_SIGN_COMPARE
GCC_WARN_MULTIPLE_DEFINITION_TYPES_FOR_SELECTOR GCC_WARN_STRICT_SELECTOR_MATCH
GCC_WARN_UNDECLARED_SELECTOR CLANG_WARN_DEPRECATED_OBJC_IMPLEMENTATIONS
CLANG_WARN_CXX0X_EXTENSIONS CLANG_WARN_ATOMIC_IMPLICIT_SEQ_CST
GCC_WARN_UNUSED_PARAMETER GCC_WARN_UNUSED_VARIABLE GCC_WARN_UNUSED_VALUE
GCC_WARN_ALLOW_INCOMPLETE_PROTOCOL GCC_WARN_ABOUT_DEPRECATED_FUNCTIONS
GCC_WARN_ABOUT_INVALID_OFFSETOF_MACRO GCC_WARN_ABOUT_POINTER_SIGNEDNESS
GCC_WARN_ABOUT_MISSING_NEWLINE CLANG_WARN_INFINITE_RECURSION
CLANG_WARN_SUSPICIOUS_MOVE CLANG_WARN_RANGE_LOOP_ANALYSIS
CLANG_WARN_SEMICOLON_BEFORE_METHOD_BODY USE_HEADERMAP ALWAYS_SEARCH_USER_PATHS
HEADERMAP_INCLUDES_FLAT_ENTRIES_FOR_TARGET_BEING_BUILT LD_WARN_UNUSED_DYLIBS
LD_WARN_DUPLICATE_LIBRARIES LINKER_DISPLAYS_MANGLED_NAMES LD_EXPORT_SYMBOLS
LD_NO_PIE LD_GENERATE_MAP_FILE LINK_WITH_STANDARD_LIBRARIES
KEEP_PRIVATE_EXTERNS DEAD_CODE_STRIPPING LD_EXPORT_GLOBAL_SYMBOLS
LD_DONT_RUN_DEDUPLICATION LD_DETERMINISTIC_MODE LIBTOOL_DETERMINISTIC_MODE
LD_DEBUG_VARIANT STRIP_INSTALLED_PRODUCT COPY_PHASE_STRIP
DEPLOYMENT_POSTPROCESSING SKIP_INSTALL SEPARATE_STRIP
CREATE_INFOPLIST_SECTION_IN_BINARY GENERATE_INFOPLIST_FILE
ENABLE_HARDENED_RUNTIME ENABLE_DEFAULT_HEADER_SEARCH_PATHS PREBINDING
ENABLE_TESTABILITY GCC_PRECOMPILE_PREFIX_HEADER COMPILER_INDEX_STORE_ENABLE
ONLY_ACTIVE_ARCH MAKE_MERGEABLE MERGEABLE_LIBRARY
""".split()
WARNINGS = """
GCC_WARN_ABOUT_RETURN_TYPE CLANG_WARN_DIRECT_OBJC_ISA_USAGE
CLANG_WARN_OBJC_INTERFACE_IVARS CLANG_WARN_OBJC_ROOT_CLASS
CLANG_WARN_SUSPICIOUS_IMPLICIT_CONVERSION CLANG_WARN_CONSTANT_CONVERSION
CLANG_WARN_INT_CONVERSION CLANG_WARN_BOOL_CONVERSION
CLANG_WARN_ENUM_CONVERSION CLANG_WARN_FLOAT_CONVERSION
CLANG_WARN_NON_LITERAL_NULL_CONVERSION CLANG_WARN_OBJC_LITERAL_CONVERSION
CLANG_WARN_MISSING_NOESCAPE CLANG_WARN_PRAGMA_PACK CLANG_WARN_VEXING_PARSE
CLANG_WARN_DELETE_NON_VIRTUAL_DTOR CLANG_WARN_IMPLICIT_FALLTHROUGH
CLANG_WARN_IMPLICIT_SIGN_CONVERSION GCC_WARN_64_TO_32_BIT_CONVERSION
CLANG_WARN_COMMA CLANG_WARN_BLOCK_CAPTURE_AUTORELEASING
CLANG_WARN_STRICT_PROTOTYPES CLANG_WARN_QUOTED_INCLUDE_IN_FRAMEWORK_HEADER
CLANG_WARN_UNSAFE_BUFFER_USAGE CLANG_WARN_XNU_TYPED_ALLOCATORS
""".split()
VALUES = {name: ["YES", "NO"] for name in FLAGS}
VALUES.update({name: ["YES", "NO", "YES_ERROR"] for name in WARNINGS})
VALUES.update({
    "CLANG_WARN_UNREACHABLE_CODE": ["YES", "NO", "YES_AGGRESSIVE"],
    "CLANG_WARN_OBJC_REPEATED_USE_OF_WEAK": ["YES", "NO", "YES_AGGRESSIVE"],
    "GCC_WARN_UNINITIALIZED_AUTOS": ["YES", "NO", "YES_AGGRESSIVE"],
    "CLANG_WARN_UNGUARDED_AVAILABILITY": ["YES", "NO", "YES_AGGRESSIVE"],
    "GCC_C_LANGUAGE_STANDARD": [
        "ansi", "c89", "gnu89", "c99", "gnu99", "c11", "gnu11", "c17",
        "gnu17", "c23", "gnu23", "compiler-default"],
    "CLANG_CXX_LANGUAGE_STANDARD": [
        "c++98", "gnu++98", "c++0x", "gnu++0x", "c++14", "gnu++14", "c++17",
        "gnu++17", "c++20", "gnu++20", "c++23", "gnu++23", "compiler-default"],
    "CLANG_CXX_LIBRARY": ["libc++", "compiler-default"],
    "GCC_OPTIMIZATION_LEVEL": ["0", "1", "2", "3", "s", "fast", "z"],
    "LLVM_LTO": ["YES", "YES_THIN", "NO"],
    "DEBUG_INFORMATION_FORMAT": ["dwarf", "dwarf-with-dsym", ""],
    "DEBUG_INFORMATION_VERSION": ["compiler-default", "dwarf4", "dwarf5"],
    "CLANG_DEBUG_INFORMATION_LEVEL": ["default", "line-tables-only"],
    "CLANG_X86_VECTOR_INSTRUCTIONS": [
        "default", "sse3", "ssse3", "sse4.1", "sse4.2", "avx", "avx2",
        "avx512"],
    "CLANG_CXX_STANDARD_LIBRARY_HARDENING": [
        "none", "fast", "extensive", "debug"],
    "CLANG_TRIVIAL_AUTO_VAR_INIT": [
        "default", "uninitialized", "zero", "pattern"],
    "CLANG_OMIT_FRAME_POINTERS": ["compiler-default", "YES", "NO"],
    "CLANG_ENABLE_C_TYPED_ALLOCATOR_SUPPORT": [
        "compiler-default", "YES", "NO"],
    "CLANG_ENABLE_CPLUSPLUS_TYPED_ALLOCATOR_SUPPORT": [
        "compiler-default", "YES", "NO"],
    "GCC_INPUT_FILETYPE": [
        "automatic", "sourcecode.cpp.cpp", "sourcecode.cpp.objcpp"],
    "GCC_PREPROCESSOR_DEFINITIONS": [
        "A=1 B", "$(inherited) S=\\\"x\\\"", "'Q=a b'", "V=$(CURRENT_ARCH)"],
    "GCC_PREPROCESSOR_DEFINITIONS_NOT_USED_IN_PRECOMPS": ["NP=1"],
    "OTHER_CFLAGS": ["-DOC=1", "$(inherited) -Wall -Wextra", "-DX='a b'"],
    "OTHER_CPLUSPLUSFLAGS": ["-DOCPP=1", "$(OTHER_CFLAGS) -DP"],
    "OTHER_CFLAGS_normal": ["-DOCN=1"],
    "OTHER_LDFLAGS": [
        "-lz", "-ObjC -lc++", "-framework CoreFoundation", "-Wl,-dead_strip"],
    "WARNING_CFLAGS": ["-Wall", "-Wno-unused -Wextra", "-Weverything"],
    "WARNING_LDFLAGS": ["-Wl,-w"],
    "HEADER_SEARCH_PATHS": [
        "inc", "$(SRCROOT)/inc /usr/local/include", "\\\"$(SRCROOT)/a b\\\"",
        "inc/**", "$(inherited) inc inc"],
    "USER_HEADER_SEARCH_PATHS": ["inc", "$(SRCROOT)/inc/**"],
    "SYSTEM_HEADER_SEARCH_PATHS": ["inc", "$(SRCROOT)/inc other"],
    "FRAMEWORK_SEARCH_PATHS": ["fw", "$(SRCROOT)/fw/**"],
    "SYSTEM_FRAMEWORK_SEARCH_PATHS": ["fw", "$(SRCROOT)/fw"],
    "LIBRARY_SEARCH_PATHS": ["lib", "$(SRCROOT)/lib $(inherited)"],
    "PRODUCT_NAME": [
        "$(TARGET_NAME)", "My $(TARGET_NAME)", "x-$(TARGET_NAME).y"],
    "EXECUTABLE_PREFIX": ["pre"],
    "EXECUTABLE_SUFFIX": [".suf"],
    "LD_RUNPATH_SEARCH_PATHS": [
        "@loader_path/../Frameworks", "$(inherited) @executable_path /x"],
    "LD_DYLIB_INSTALL_NAME": ["@rpath/$(EXECUTABLE_PATH)", "/x/y.dylib"],
    "DYLIB_INSTALL_NAME_BASE": ["@rpath", "/usr/lib"],
    "DYLIB_CURRENT_VERSION": ["1", "1.2.3"],
    "DYLIB_COMPATIBILITY_VERSION": ["1", ""],
    "INSTALL_PATH": ["/usr/local/lib", "@executable_path", ""],
    "INIT_ROUTINE": ["_init_me"],
    "LD_ENTRY_POINT": ["_main"],
    "LD_CLIENT_NAME": ["me"],
    "LD_ENVIRONMENT": ["DYLD_X=/a"],
    "LD_DYLIB_ALLOWABLE_CLIENTS": ["a b"],
    "LD_SHARED_CACHE_ELIGIBLE": ["Automatic", "NO"],
    "REEXPORTED_LIBRARY_NAMES": ["z"],
    "REEXPORTED_FRAMEWORK_NAMES": ["CoreFoundation"],
    "ORDER_FILE": ["order.txt", "$(SRCROOT)/order.txt"],
    "EXPORTED_SYMBOLS_FILE": ["exp.txt"],
    "UNEXPORTED_SYMBOLS_FILE": ["unexp.txt"],
    "OTHER_LIBTOOLFLAGS": ["-no_warning_for_no_symbols"],
    "PRODUCT_SPECIFIC_LDFLAGS": ["-Wl,-w"],
    "PRODUCT_SPECIFIC_CFLAGS": ["-DPS"],
    "PER_ARCH_CFLAGS_arm64": ["-DPAA"],
    "PER_VARIANT_CFLAGS_normal": ["-DPVN"],
    "OTHER_CFLAGS_arm64": ["-DOCA"],
    "OTHER_LDFLAGS_arm64": ["-Wl,-w"],
    "OPTIMIZATION_CFLAGS": ["-DOPT"],
    "GCC_PREFIX_HEADER": ["pre.h", "$(SRCROOT)/pre.h"],
    "MACOSX_DEPLOYMENT_TARGET": ["10.15", "11.0", "12.3", "14.0", "26.0"],
    "IPHONEOS_DEPLOYMENT_TARGET": ["12.0", "14.1", "16.0", "26.0"],
    "MACH_O_TYPE": [
        "mh_execute", "mh_dylib", "mh_bundle", "staticlib", "mh_object"],
    "STRIP_STYLE": ["all", "non-global", "debugging"],
    "STRIPFLAGS": ["-x"],
    "ARCHS": ["arm64", "x86_64", "x86_64 arm64", "$(ARCHS_STANDARD)"],
    "EXCLUDED_ARCHS": ["x86_64", "arm64"],
    "CURRENT_PROJECT_VERSION": ["7", "1.2"],
    "VERSIONING_SYSTEM": ["", "apple-generic"],
    "MODULE_NAME": ["mod"],
    "PRODUCT_MODULE_NAME": ["ProdMod"],
    "GCC_VERSION": ["com.apple.compilers.llvm.clang.1_0", ""],
    "GCC_PRODUCT_TYPE_PREPROCESSOR_DEFINITIONS": ["PT=1"],
    "ENABLE_TESTING_SEARCH_PATHS": ["YES"],
    "GCC_OBJC_ABI_VERSION": ["2", ""],
    "LLVM_VECTORIZE_LOOPS": ["YES", "NO"],
    "CC": ["clang"],
    "ALTERNATE_LINKER": ["ld"],
    "LINKER_DRIVER": ["clang"],
    "OTHER_LDFLAGS_normal": ["-Wl,-w"],
    "CLANG_ENABLE_PREFIX_MAPPING": ["YES"],
    "INFOPLIST_FILE": ["Info.plist"],
    "CODE_SIGN_IDENTITY": ["-", ""],
    "CODE_SIGNING_ALLOWED": ["NO", "YES"],
    "CODE_SIGN_ENTITLEMENTS": ["e.entitlements"],
})
SOURCES = {
    "a.c": "sourcecode.c.c",
    "b.cpp": "sourcecode.cpp.cpp",
    "c.m": "sourcecode.c.objc",
    "d.mm": "sourcecode.cpp.objcpp",
    "e.S": "sourcecode.asm",
    "f.s": "sourcecode.asm",
    "a.cc": "sourcecode.cpp.cpp",
    "main.c": "sourcecode.c.c",
}
TEXT = {
    "a.c": "int a_c(void) { return 0; }\n",
    "b.cpp": "int b_cpp() { return 0; }\n",
    "c.m": "int c_m(void) { return 0; }\n",
    "d.mm": "int d_mm() { return 0; }\n",
    "e.S": "#define X 1\n.globl _e_s\n_e_s: .long X\n",
    "f.s": ".globl _f_s\n_f_s: .long 1\n",
    "a.cc": "int a_cc() { return 0; }\n",
    "main.c": "int main(void); int main(void) { return 0; }\n",
}
TYPES = {
    "tool": ("com.apple.product-type.tool",
        "%s", "compiled.mach-o.executable"),
    "static": ("com.apple.product-type.library.static",
        "lib%s.a", "archive.ar"),
    "dynamic": ("com.apple.product-type.library.dynamic",
        "lib%s.dylib", "compiled.mach-o.dylib"),
    "bundle": ("com.apple.product-type.bundle",
        "%s.bundle", "wrapper.cfbundle"),
    "framework": ("com.apple.product-type.framework",
        "%s.framework", "wrapper.framework"),
    "app": ("com.apple.product-type.application",
        "%s.app", "wrapper.application"),
}
FILE_FLAGS = ["-DFF", "-Wno-all -DG=1", "-fno-objc-arc", "-DH=\\\"q\\\"",
              "$(OTHER_CFLAGS) -DZ", "-O1 '-DS=a b'"]
FILES = {
    "inc/x/h.h": "", "a b/h.h": "", "other/h.h": "", "fw/y/z": "",
    "lib/z": "", "pre.h": "#define PRE 1\n", "order.txt": "_main\n",
    "exp.txt": "_*\n", "unexp.txt": "_none\n",
    "Info.plist": "{ CFBundleName = \"$(PRODUCT_NAME)\"; }\n",
    "e.entitlements": '<?xml version="1.0" encoding="UTF-8"?>\n<plist '
                      'version="1.0"><dict><key>com.apple.security.cs.'
                      'allow-jit</key><true/></dict></plist>\n'}
VARIANTS = {
    "mac": ["-configuration", "Debug", "ARCHS=arm64"],
    "mac-release": ["-configuration", "Release", "ARCHS=x86_64"],
    "universal": ["-configuration", "Debug"],
    "simulator": ["-configuration", "Debug", "-sdk", "iphonesimulator",
                  "ARCHS=arm64"],
    "ios": ["-configuration", "Debug", "-sdk", "iphoneos",
            "CODE_SIGNING_ALLOWED=NO"],
    "ios-release": ["-configuration", "Release", "-sdk", "iphoneos",
                    "CODE_SIGNING_ALLOWED=NO"]}


def is_valid(kind, name, value):
    if name != "MACH_O_TYPE":
        return True
    return kind == "bundle" or \
        kind == "framework" and value in ("staticlib", "mh_dylib")


def random_case(seed, excluded):
    r = random.Random("build-%d" % seed)
    kind = r.choice(["tool", "tool", "static", "dynamic", "bundle",
                     "framework", "app"])
    files = [f for f in SOURCES if f != "main.c" and r.random() < 0.6] or \
        ["a.c"]
    if kind in ("tool", "app"):
        files.append("main.c")
    r.shuffle(files)
    case = {"type": kind, "files": files, "flags": {}, "project": {},
            "target": {}}
    for f in files:
        if r.random() < 0.15:
            case["flags"][f] = r.choice(FILE_FLAGS)
    for _ in range(r.choice([3, 5, 8, 15, 30])):
        key = name = r.choice(sorted(VALUES))
        value = r.choice(VALUES[name])
        if not is_valid(kind, name, value) or name in excluded:
            continue
        if r.random() < 0.08:
            key += r.choice(["[arch=arm64]", "[arch=x86_64]",
                             "[sdk=macosx*]", "[sdk=iphoneos*]",
                             "[config=Debug]"])
        case[r.choice(["project", "target", "target", "target"])][key] = value
    return case


def single_cases(kind, excluded):
    """One case for each value of each setting."""
    files = ["a.c", "b.cpp", "c.m", "d.mm", "e.S"]
    if kind in ("tool", "app"):
        files.append("main.c")
    return [{"type": kind, "files": files, "flags": {}, "project": {},
             "target": {name: value}}
            for name in sorted(VALUES) if name not in excluded
            for value in VALUES[name] if is_valid(kind, name, value)]


def make_batch(directory, cases, variant):
    new_directory(directory)
    project = Project("p")
    for files in (TEXT, FILES):
        for path, text in files.items():
            write(directory + "/" + path, text)
    sources = {f: project.file(f, kind) for f, kind in SOURCES.items()}
    for name, case in cases:
        entries = [(sources[f], {"COMPILER_FLAGS": case["flags"][f]})
                   if f in case["flags"] else sources[f]
                   for f in case["files"]]
        phase = project.phase("PBXSourcesBuildPhase", name + "-src", entries)
        product_type, product, kind = TYPES[case["type"]]
        base = None
        if case["project"]:
            write(directory + "/" + name + ".xcconfig", "".join(
                "%s = %s\n" % item for item in case["project"].items()))
            base = project.file(name + ".xcconfig", "text.xcconfig")
        settings = {"PRODUCT_NAME": "$(TARGET_NAME)"}
        if case["type"] in ("app", "framework", "bundle"):
            settings["PRODUCT_BUNDLE_IDENTIFIER"] = "org.example." + name
            settings["GENERATE_INFOPLIST_FILE"] = "YES"
        settings.update(case["target"])
        project.target(name, product_type, product % name, kind, [phase],
                       {"Debug": (settings, base),
                        "Release": (settings, base)})
    settings = {"SDKROOT": "macosx", "MACOSX_DEPLOYMENT_TARGET": "11.0",
                "IPHONEOS_DEPLOYMENT_TARGET": "15.0"}
    project.write(directory, {
        "Debug": (dict(settings, GCC_OPTIMIZATION_LEVEL="0",
                       ONLY_ACTIVE_ARCH="NO"), None),
        "Release": (settings, None)})
    write(directory + "/args.json", json.dumps(
        ["-project", "p.xcodeproj", "-alltargets"] + VARIANTS[variant] +
        ["-IDEBuildingContinueBuildingAfterErrors=YES", "-verbose",
         "build"]))
    write(directory + "/cases.json", json.dumps(cases))


class Normalizer(oracle.PlanNormalizer):
    def __init__(self, project, apple):
        self.pairs = [(project, "<SRC>")]
        if apple:
            self.pairs.append((oracle.MAC_XCODE + "Toolchains/XcodeDefault"
                               ".xctoolchain/usr/bin", "<BIN>"))


def steps_of(text, project, apple):
    """{target: {(kind, title, architecture): command}}"""
    side = oracle.PlanSide(oracle.parse_steps(text),
                           Normalizer(project, apple))
    out = {}
    for key, step in side.keyed().items():
        command = step["command"]
        if apple:
            command = oracle.drop_skipped_arguments(command)
        out.setdefault(key[0], {})[key[1:4]] = command
    return out


def failed_targets(text):
    parts = text.split("commands failed:")
    return set(re.findall(r"in target '([^']+)'", parts[-1])) \
        if len(parts) > 1 else set()


def compare_batch(options, directory):
    """[(name, case, [(kind, title, lines)])] of the cases that differ."""
    text = read(directory + "/apple.out")
    remote = re.search(r"(/Users/\S+?/%s/\S+?/\d+)(?=[/\s])" %
                       re.escape(options.remote), text)
    apple = steps_of(text, remote.group(1) if remote else "/none", True)
    failed = failed_targets(read(directory + "/apple.err"))
    args = [a for a in json.loads(read(directory + "/args.json"))
            if not a.startswith("-IDE")]
    text, error, code = run_ours(options, directory, args + ["-dry-run"])
    ours = steps_of(text, os.path.realpath(directory), False)
    if code:
        print("xc-project-build failed in %s: %s" % (directory, error[-500:]))
    out = []
    for name, case in json.loads(read(directory + "/cases.json")):
        a, o = apple.get(name, {}), ours.get(name, {})
        differences = []
        for key in sorted(set(a) | set(o)):
            title = " ".join(key[:2])
            # Without EAGER_LINKING, the step is not needed.
            if "EagerLinkingTBDs" in title:
                continue
            if key not in o:
                differences.append(("only-apple", title, []))
            elif key not in a:
                # Apple stopped the target at an error.
                if name not in failed or not a:
                    differences.append(("only-ours", title, []))
            elif a[key] != o[key]:
                differences.append((key[0], title, [
                    line.strip()
                    for line in oracle.diff_commands(a[key], o[key])]))
        if differences:
            out.append((name, case, differences))
    return out


def print_difference(name, case, differences):
    print("--- %s %s" % (name, json.dumps(case)))
    groups = {}
    for kind, title, lines in differences:
        key = kind if not kind.startswith("only") else kind + " " + title
        groups.setdefault((key, tuple(lines)), []).append(title)
    for (kind, lines), titles in groups.items():
        print("  %s (%d)" % (kind, len(titles)))
        for line in lines:
            print("      " + line[:400])


def signature(differences):
    """What differs, without the names of the case."""
    out = set()
    for kind, title, lines in differences:
        for line in lines or [title.split()[0]]:
            out.add(re.sub(r"[RST]\d+", "N", kind + "|" + line))
    return out


def smaller(case):
    for level in ("project", "target", "flags"):
        for key in case[level]:
            new = copy.deepcopy(case)
            del new[level][key]
            yield new
    for f in case["files"]:
        if len(case["files"]) > 1 and f != "main.c":
            new = copy.deepcopy(case)
            new["files"].remove(f)
            new["flags"].pop(f, None)
            yield new


def reduce_cases(options, found):
    """Shrinks all cases at the same time, one round per batch."""
    current = {name: (case, d) for name, case, d in found}
    active = set(current)
    for _ in range(options.rounds):
        candidates = []
        origin = {}
        for name in sorted(active):
            for case in smaller(current[name][0]):
                new = "R%d" % len(candidates)
                candidates.append((new, case))
                origin[new] = name
        if not candidates:
            break
        done = set()
        for new, case, differences in run_cases(
                options, options.work + "/reduce", candidates):
            name = origin[new]
            if name not in done and \
                    signature(differences) & signature(current[name][1]):
                done.add(name)
                current[name] = (case, differences)
        active = done
    return [(name,) + current[name] for name in sorted(current)]


def run_cases(options, root, cases):
    size = options.size or 60
    if not options.only_compare:
        new_directory(root)
        for i in range(0, len(cases), size):
            make_batch("%s/%04d" % (root, i), cases[i:i + size],
                       options.variant)
        run_apple(options, root)
    return [entry for directory in sorted(os.listdir(root))
            for entry in compare_batch(options, root + "/" + directory)]


def run(options):
    excluded = options.exclude.split(",")
    name = options.single or options.first
    if options.cases:
        cases = [("C%d" % i, json.loads(line)) for i, line in
                 enumerate(read(options.cases).splitlines())]
        name = os.path.basename(options.cases)
    elif options.single:
        cases = [("T%d" % i, case) for i, case in
                 enumerate(single_cases(options.single, excluded))]
    else:
        cases = [("S%d" % seed, random_case(seed, excluded)) for seed in
                 range(options.first, options.first + options.count)]
    found = run_cases(options, "%s/build-%s-%s" % (
        options.work, options.variant, name),
        cases)
    print("%d of %d cases differ" % (len(found), len(cases)))
    kinds = {}
    for name, _, differences in found:
        for text in signature(differences):
            kinds.setdefault(text, []).append(name)
    for text, names in sorted(kinds.items(), key=lambda kv: -len(kv[1])):
        print("%5d %s %s" % (len(names), text[:300], names[:3]))
    if options.reduce:
        found = reduce_cases(options, found[:options.reduce])
    for entry in found[:options.show]:
        print_difference(*entry)
