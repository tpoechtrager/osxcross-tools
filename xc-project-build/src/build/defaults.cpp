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


#include "build/defaults.h"

#include <string>

#include "common/base/util/text.h"

namespace build {

const char *const XcodeVersion = "27.3";
const char *const XcodeBuildVersion = "27C47";
namespace {

struct Default {
  const char *name;
  const char *value;
};

const Default Defaults[] = {
    {"ALWAYS_SEARCH_USER_PATHS", "YES"},
    {"ALWAYS_EMBED_SWIFT_STANDARD_LIBRARIES", "NO"},
    {"ARCHS", "$(ARCHS_STANDARD)"},
    {"ARCHS_BASE", "$(ARCHS)"},
    {"BUILD_DIR", "$(SYMROOT)"},
    {"BUILD_ROOT", "$(SYMROOT)"},
    {"BUILD_STYLE", ""},
    {"BUILD_VARIANTS", "normal"},
    {"BUILT_PRODUCTS_DIR", "$(CONFIGURATION_BUILD_DIR)"},
    {"CODESIGNING_FOLDER_PATH", "$(TARGET_BUILD_DIR)/$(FULL_PRODUCT_NAME)"},
    {"CODE_SIGNING_ALLOWED", "YES"},
    {"CONFIGURATION_BUILD_DIR",
     "$(BUILD_DIR)/$(CONFIGURATION)$(EFFECTIVE_PLATFORM_NAME)"},
    {"CONFIGURATION_TEMP_DIR",
     "$(PROJECT_TEMP_DIR)/$(CONFIGURATION)$(EFFECTIVE_PLATFORM_NAME)"},
    {"COPY_PHASE_STRIP", "YES"},
    {"CURRENT_ARCH", "undefined_arch"},
    {"CURRENT_VARIANT", "normal"},
    {"DEAD_CODE_STRIPPING", "NO"},
    {"DEBUG_INFORMATION_FORMAT", "dwarf"},
    {"DEPLOYMENT_LOCATION", "NO"},
    {"DEPLOYMENT_POSTPROCESSING", "NO"},
    {"DERIVED_FILES_DIR", "$(DERIVED_FILE_DIR)"},
    {"DERIVED_FILE_DIR", "$(TARGET_TEMP_DIR)/DerivedSources"},
    {"DERIVED_SOURCES_DIR", "$(DERIVED_FILE_DIR)"},
    {"DSTROOT", "/tmp/$(PROJECT_NAME).dst"},
    {"DWARF_DSYM_FILE_NAME", "$(FULL_PRODUCT_NAME).dSYM"},
    {"DWARF_DSYM_FOLDER_PATH", "$(CONFIGURATION_BUILD_DIR)"},
    {"DYNAMIC_LIBRARY_EXTENSION", "dylib"},
    {"ENABLE_DEFAULT_HEADER_SEARCH_PATHS", "YES"},
    {"ENABLE_ENHANCED_SECURITY", "NO"},
    {"ENABLE_HEADER_DEPENDENCIES", "YES"},
    {"ENABLE_POINTER_AUTHENTICATION", "$(ENABLE_ENHANCED_SECURITY)"},
    {"EXCLUDED_RECURSIVE_SEARCH_PATH_SUBDIRECTORIES",
     "*.nib *.lproj *.framework *.gch *.xcode* *.xcassets *.icon (*) "
     ".DS_Store CVS .svn .git .hg *.pbproj *.pbxproj"},
    {"FRAMEWORK_VERSION", "A"},
    {"GENERATE_PKGINFO_FILE", "NO"},
    {"GCC_PFE_FILE_C_DIALECTS", "c objective-c c++ objective-c++"},
    {"GCC_TREAT_WARNINGS_AS_ERRORS", "NO"},
    {"GCC_VERSION", "com.apple.compilers.llvm.clang.1_0"},
    {"GCC_VERSION_IDENTIFIER", "com_apple_compilers_llvm_clang_1_0"},
    {"INFOPLIST_EXPAND_BUILD_SETTINGS", "YES"},
    {"INFOPLIST_OUTPUT_FORMAT", "same-as-input"},
    {"INSTALL_DIR", "$(INSTALL_ROOT)$(INSTALL_PATH)"},
    {"INSTALL_MODE_FLAG", "u+w,go-w,a+rX"},
    {"INSTALL_ROOT", "$(DSTROOT)"},
    {"LD_DEPENDENCY_INFO_FILE", "$(OBJECT_FILE_DIR_$(CURRENT_VARIANT))/"
                                "$(CURRENT_ARCH)/"
                                "$(PRODUCT_NAME)_dependency_info.dat"},
    {"LD_MAP_FILE_PATH", "$(TARGET_TEMP_DIR)/$(PRODUCT_NAME)-LinkMap-"
                         "$(CURRENT_VARIANT)-$(CURRENT_ARCH).txt"},
    {"LIBRARY_FLAG_NOSPACE", "YES"},
    {"LINK_WITH_STANDARD_LIBRARIES", "YES"},
    {"LOCAL_ADMIN_APPS_DIR", "/Applications/Utilities"},
    {"LOCAL_APPS_DIR", "/Applications"},
    {"LOCAL_DEVELOPER_DIR", "/Library/Developer"},
    {"LOCAL_LIBRARY_DIR", "/Library"},
    {"OBJECT_FILE_DIR", "$(TARGET_TEMP_DIR)/Objects"},
    {"OBJECT_FILE_DIR_normal", "$(OBJECT_FILE_DIR)-normal"},
    {"OBJROOT", "$(SYMROOT)"},
    {"ONLY_ACTIVE_ARCH", "NO"},
    {"PER_ARCH_OBJECT_FILE_DIR",
     "$(OBJECT_FILE_DIR_$(CURRENT_VARIANT))/$(CURRENT_ARCH)"},
    {"PER_VARIANT_OBJECT_FILE_DIR", "$(OBJECT_FILE_DIR_$(CURRENT_VARIANT))"},
    {"PLIST_FILE_OUTPUT_FORMAT", "same-as-input"},
    {"PROJECT_DERIVED_FILE_DIR", "$(PROJECT_TEMP_DIR)/DerivedSources"},
    {"PROJECT_TEMP_DIR", "$(PROJECT_TEMP_ROOT)/$(PROJECT_NAME).build"},
    {"PROJECT_TEMP_ROOT", "$(OBJROOT)"},
    {"RECURSIVE_SEARCH_PATHS_FOLLOW_SYMLINKS", "YES"},
    {"REMOVE_CVS_FROM_RESOURCES", "YES"},
    {"REMOVE_GIT_FROM_RESOURCES", "YES"},
    {"REMOVE_HG_FROM_RESOURCES", "YES"},
    {"REMOVE_SVN_FROM_RESOURCES", "YES"},
    {"SHALLOW_BUNDLE", "NO"},
    {"SHARED_DERIVED_FILE_DIR", "$(BUILT_PRODUCTS_DIR)/DerivedSources"},
    {"SHARED_PRECOMPS_DIR", "$(OBJROOT)/SharedPrecompiledHeaders"},
    {"SKIP_INSTALL", "NO"},
    {"STRINGS_FILE_OUTPUT_ENCODING", "UTF-16"},
    {"STRIP_INSTALLED_PRODUCT", "YES"},
    {"STRIP_STYLE", "all"},
    {"SYMROOT", "$(PROJECT_DIR)/build"},
    {"SYSTEM_APPS_DIR", "/Applications"},
    {"SYSTEM_LIBRARY_DIR", "/System/Library"},
    {"TARGET_BUILD_DIR", "$(CONFIGURATION_BUILD_DIR)"},
    {"TARGET_TEMP_DIR", "$(CONFIGURATION_TEMP_DIR)/$(TARGET_NAME).build"},
    {"TEMP_DIR", "$(TARGET_TEMP_DIR)"},
    {"TEMP_FILES_DIR", "$(TEMP_DIR)"},
    {"TEMP_FILE_DIR", "$(TEMP_DIR)"},
    {"TEMP_ROOT", "$(OBJROOT)"},
    {"UNINSTALLED_PRODUCTS_DIR", "$(TEMP_ROOT)/UninstalledProducts"},
    {"USER_APPS_DIR", "$(HOME)/Applications"},
    {"USER_LIBRARY_DIR", "$(HOME)/Library"},
    {"USE_HEADERMAP", "YES"},
    {"VERSION_INFO_BUILDER", "$(USER)"},
    {"VERSION_INFO_FILE", "$(PRODUCT_NAME)_vers.c"},
    {"VERSION_INFO_STRING", "\"@(#)PROGRAM:$(PRODUCT_NAME)  "
                            "PROJECT:$(PROJECT_NAME)-"
                            "$(CURRENT_PROJECT_VERSION)\""},
    // The version of Xcode that xc-project-build follows, as the xcodebuild
    // of OSXCross reports it with -version. Info.plist files get it.
    {"XCODE_PRODUCT_BUILD_VERSION", XcodeBuildVersion},
    {"XCODE_VERSION_ACTUAL", "2730"},
    {"XCODE_VERSION_MAJOR", "2700"},
    {"XCODE_VERSION_MINOR", "2730"},
    {"arch", "$(CURRENT_ARCH)"},
    {"variant", "$(CURRENT_VARIANT)"},
};

// The settings of every target that has a product; an aggregate target has
// none of them (measured with schemes-user).
const Default ProductDefaults[] = {
    {"EXECUTABLE_NAME", "$(EXECUTABLE_PREFIX)$(PRODUCT_NAME)"
                        "$(EXECUTABLE_VARIANT_SUFFIX)$(EXECUTABLE_SUFFIX)"},
    {"EXECUTABLE_PATH", "$(EXECUTABLE_NAME)"},
    {"FULL_PRODUCT_NAME", "$(EXECUTABLE_NAME)"},
    {"LIBRARY_FLAG_PREFIX", "-l"},
    {"PRODUCT_MODULE_NAME", "$(PRODUCT_NAME:c99extidentifier)"},
};

// Settings that decide the arguments of the compiler and linker. The values
// are those of Xcode 26.6 for a project that does not set them.
const Default FlagDefaults[] = {
    {"DEFINES_MODULE", "NO"},
    // The linker does not sign when Xcode signs the product afterwards.
    {"AD_HOC_CODE_SIGNING_ALLOWED", "YES"},
};

// The settings of the bundle layout that a product type uses. A deep
// bundle (macOS) has Contents/ with MacOS/ and Resources/; a shallow one
// (iOS and the other platforms) has everything at its top. As in Xcode, a
// setting for each value of SHALLOW_BUNDLE lets a project choose.
const Default WrapperDefaults[] = {
    {"WRAPPER_SUFFIX", ".$(WRAPPER_EXTENSION)"},
    {"WRAPPER_NAME", "$(WRAPPER_PREFIX)$(PRODUCT_NAME)$(WRAPPER_SUFFIX)"},
    {"FULL_PRODUCT_NAME", "$(WRAPPER_NAME)"},
    {"CONTENTS_FOLDER_PATH",
     "$(CONTENTS_FOLDER_PATH_SHALLOW_BUNDLE_$(SHALLOW_BUNDLE))"},
    {"CONTENTS_FOLDER_PATH_SHALLOW_BUNDLE_NO", "$(WRAPPER_NAME)/Contents"},
    {"CONTENTS_FOLDER_PATH_SHALLOW_BUNDLE_YES", "$(WRAPPER_NAME)"},
    {"EXECUTABLE_FOLDER_PATH",
     "$(EXECUTABLE_FOLDER_PATH_SHALLOW_BUNDLE_$(SHALLOW_BUNDLE))"},
    {"EXECUTABLE_FOLDER_PATH_SHALLOW_BUNDLE_NO",
     "$(CONTENTS_FOLDER_PATH)/MacOS"},
    {"EXECUTABLE_FOLDER_PATH_SHALLOW_BUNDLE_YES", "$(CONTENTS_FOLDER_PATH)"},
    {"UNLOCALIZED_RESOURCES_FOLDER_PATH",
     "$(UNLOCALIZED_RESOURCES_FOLDER_PATH_SHALLOW_BUNDLE_"
     "$(SHALLOW_BUNDLE))"},
    {"UNLOCALIZED_RESOURCES_FOLDER_PATH_SHALLOW_BUNDLE_NO",
     "$(CONTENTS_FOLDER_PATH)/Resources"},
    {"UNLOCALIZED_RESOURCES_FOLDER_PATH_SHALLOW_BUNDLE_YES",
     "$(CONTENTS_FOLDER_PATH)"},
    {"EXECUTABLE_PATH", "$(EXECUTABLE_FOLDER_PATH)/$(EXECUTABLE_NAME)"},
    {"INFOPLIST_PATH", "$(CONTENTS_FOLDER_PATH)/Info.plist"},
    {"PKGINFO_PATH", "$(CONTENTS_FOLDER_PATH)/PkgInfo"},
    {"EXECUTABLES_FOLDER_PATH", "$(CONTENTS_FOLDER_PATH)/Executables"},
    {"EXTENSIONS_FOLDER_PATH", "$(CONTENTS_FOLDER_PATH)/Extensions"},
    {"FRAMEWORKS_FOLDER_PATH", "$(CONTENTS_FOLDER_PATH)/Frameworks"},
    {"SHARED_FRAMEWORKS_FOLDER_PATH",
     "$(CONTENTS_FOLDER_PATH)/SharedFrameworks"},
    {"PLUGINS_FOLDER_PATH", "$(CONTENTS_FOLDER_PATH)/PlugIns"},
    {"SHARED_SUPPORT_FOLDER_PATH", "$(CONTENTS_FOLDER_PATH)/SharedSupport"},
    {"PUBLIC_HEADERS_FOLDER_PATH", "$(CONTENTS_FOLDER_PATH)/Headers"},
    {"PRIVATE_HEADERS_FOLDER_PATH", "$(CONTENTS_FOLDER_PATH)/PrivateHeaders"},
    {"MODULES_FOLDER_PATH", "$(CONTENTS_FOLDER_PATH)/Modules"},
    {"SYSTEM_EXTENSIONS_FOLDER_PATH",
     "$(SYSTEM_EXTENSIONS_FOLDER_PATH_SHALLOW_BUNDLE_$(SHALLOW_BUNDLE))"},
    {"SYSTEM_EXTENSIONS_FOLDER_PATH_SHALLOW_BUNDLE_NO",
     "$(CONTENTS_FOLDER_PATH)/Library/SystemExtensions"},
    {"SYSTEM_EXTENSIONS_FOLDER_PATH_SHALLOW_BUNDLE_YES",
     "$(CONTENTS_FOLDER_PATH)/SystemExtensions"},
    {"XPCSERVICES_FOLDER_PATH", "$(CONTENTS_FOLDER_PATH)/XPCServices"},
    {"LOCALIZED_RESOURCES_FOLDER_PATH",
     "$(UNLOCALIZED_RESOURCES_FOLDER_PATH)/$(DEVELOPMENT_LANGUAGE).lproj"},
    {"DOCUMENTATION_FOLDER_PATH",
     "$(LOCALIZED_RESOURCES_FOLDER_PATH)/Documentation"},
    {"JAVA_FOLDER_PATH", "$(UNLOCALIZED_RESOURCES_FOLDER_PATH)/Java"},
    {"SCRIPTS_FOLDER_PATH", "$(UNLOCALIZED_RESOURCES_FOLDER_PATH)/Scripts"},
};

// Frameworks keep their files in Versions/A on macOS, with Info.plist in
// Resources/ and the signature on Versions/A.
const Default FrameworkLayoutDefaults[] = {
    {"VERSIONS_FOLDER_PATH",
     "$(VERSIONS_FOLDER_PATH_SHALLOW_BUNDLE_$(SHALLOW_BUNDLE))"},
    {"VERSIONS_FOLDER_PATH_SHALLOW_BUNDLE_NO", "$(WRAPPER_NAME)/Versions"},
    {"VERSIONS_FOLDER_PATH_SHALLOW_BUNDLE_YES", "$(WRAPPER_NAME)"},
    {"CONTENTS_FOLDER_PATH_SHALLOW_BUNDLE_NO",
     "$(VERSIONS_FOLDER_PATH)/$(FRAMEWORK_VERSION)"},
    {"EXECUTABLE_FOLDER_PATH_SHALLOW_BUNDLE_NO", "$(CONTENTS_FOLDER_PATH)"},
    {"EXECUTABLES_FOLDER_PATH", "$(LOCALIZED_RESOURCES_FOLDER_PATH)"},
    {"INFOPLIST_PATH", "$(UNLOCALIZED_RESOURCES_FOLDER_PATH)/Info.plist"},
    {"PKGINFO_PATH", "$(WRAPPER_NAME)/PkgInfo"},
    {"SHARED_SUPPORT_FOLDER_PATH", "$(UNLOCALIZED_RESOURCES_FOLDER_PATH)"},
    {"CODESIGNING_FOLDER_PATH", "$(TARGET_BUILD_DIR)/$(CONTENTS_FOLDER_PATH)"},
};

const Default DylibDefaults[] = {
    {"DYLIB_INSTALL_NAME_BASE", "$(INSTALL_PATH)"},
    {"LD_DYLIB_INSTALL_NAME",
     "$(DYLIB_INSTALL_NAME_BASE:standardizepath)/$(EXECUTABLE_PATH)"},
    {"STRIP_STYLE", "debugging"},
};

// What product types have in common.
enum ProductTrait {
  WRAPPER = 1,      // a bundle with WRAPPER_EXTENSION
  FRAMEWORK = 2,    // the layout of a framework
  DYLIB = 4,        // DylibDefaults
  APPLICATION = 8,  // an app
  NO_CATALYST = 16, // no Mac Catalyst unless the project asks for it
  EXTENSION = 32,   // AppExtensionDefaults
};

// One product type: the settings of its own, after those of the layout
// that it uses.
struct ProductType {
  const char *identifier;
  unsigned traits; // ProductTrait
  const Default *own;
  size_t ownCount;
  // An entitlement that every program of the type has, or nullptr.
  const char *entitlement;
};

const Default ToolDefaults[] = {
    {"GCC_INLINES_ARE_PRIVATE_EXTERN", "YES"},
    {"GCC_SYMBOLS_PRIVATE_EXTERN", "YES"},
    {"MACH_O_TYPE", "mh_execute"},
    {"PACKAGE_TYPE", "com.apple.package-type.mach-o-executable"},
    {"INSTALL_PATH", "/usr/local/bin"},
};

const Default StaticLibraryDefaults[] = {
    {"CODE_SIGNING_ALLOWED", "NO"},
    {"MACH_O_TYPE", "staticlib"},
    {"PACKAGE_TYPE", "com.apple.package-type.static-library"},
    {"EXECUTABLE_PREFIX", "lib"},
    {"EXECUTABLE_SUFFIX", ".a"},
    {"EXECUTABLE_EXTENSION", "a"},
    {"INSTALL_PATH", "/usr/local/lib"},
    {"PUBLIC_HEADERS_FOLDER_PATH", "/usr/local/include"},
    {"PRIVATE_HEADERS_FOLDER_PATH", "/usr/local/include"},
    {"STRIP_STYLE", "debugging"},
    // Static libraries are built without -gmodules.
    {"CLANG_ENABLE_MODULE_DEBUGGING", "NO"},
};

const Default ObjectFileDefaults[] = {
    {"CODE_SIGNING_ALLOWED", "NO"},
    {"MACH_O_TYPE", "mh_object"},
    {"PACKAGE_TYPE", "com.apple.package-type.mach-o-objfile"},
    {"EXECUTABLE_SUFFIX", ".o"},
    {"EXECUTABLE_EXTENSION", "o"},
    {"INSTALL_PATH", "$(HOME)/Objects"},
    // Not installed, even with an INSTALL_PATH.
    {"SKIP_INSTALL", "YES"},
    {"GCC_INLINES_ARE_PRIVATE_EXTERN", "YES"},
    {"KEEP_PRIVATE_EXTERNS", "YES"},
    {"LINK_WITH_STANDARD_LIBRARIES", "NO"},
    {"PUBLIC_HEADERS_FOLDER_PATH", "/usr/local/include"},
    {"PRIVATE_HEADERS_FOLDER_PATH", "/usr/local/include"},
    {"STRIP_STYLE", "debugging"},
    // Also for iOS, where other products are dead stripped.
    {"DEAD_CODE_STRIPPING", "NO"},
};

const Default DynamicLibraryDefaults[] = {
    // Measured for dynamic libraries; frameworks have no such defaults.
    {"DYLIB_COMPATIBILITY_VERSION", "1"},
    {"DYLIB_CURRENT_VERSION", "1"},
    {"GCC_INLINES_ARE_PRIVATE_EXTERN", "YES"},
    {"MACH_O_TYPE", "mh_dylib"},
    {"PACKAGE_TYPE", "com.apple.package-type.mach-o-dylib"},
    {"EXECUTABLE_SUFFIX", ".dylib"},
    {"EXECUTABLE_EXTENSION", "dylib"},
    {"INSTALL_PATH", "/usr/local/lib"},
    {"PUBLIC_HEADERS_FOLDER_PATH", "/usr/local/include"},
    {"PRIVATE_HEADERS_FOLDER_PATH", "/usr/local/include"},
};

const Default FrameworkDefaults[] = {
    {"GCC_INLINES_ARE_PRIVATE_EXTERN", "YES"},
    {"MACH_O_TYPE", "mh_dylib"},
    {"PACKAGE_TYPE", "com.apple.package-type.wrapper.framework"},
    {"PRODUCT_BUNDLE_PACKAGE_TYPE", "FMWK"},
    {"WRAPPER_EXTENSION", "framework"},
    {"EXECUTABLE_NAME", "$(EXECUTABLE_PREFIX)$(PRODUCT_NAME)"
                        "$(EXECUTABLE_VARIANT_SUFFIX)$(EXECUTABLE_SUFFIX)"},
    {"INSTALL_PATH", "$(LOCAL_LIBRARY_DIR)/Frameworks"},
};

const Default StaticFrameworkDefaults[] = {
    {"MACH_O_TYPE", "staticlib"},
    {"PACKAGE_TYPE", "com.apple.package-type.wrapper.framework.static"},
    {"PRODUCT_BUNDLE_PACKAGE_TYPE", "FMWK"},
    {"WRAPPER_EXTENSION", "framework"},
    {"EXECUTABLE_NAME", "$(EXECUTABLE_PREFIX)$(PRODUCT_NAME)"
                        "$(EXECUTABLE_VARIANT_SUFFIX)$(EXECUTABLE_SUFFIX)"},
    {"INSTALL_PATH", "$(LOCAL_LIBRARY_DIR)/Frameworks"},
    {"STRIP_STYLE", "debugging"},
};

const Default ApplicationDefaults[] = {
    {"GCC_INLINES_ARE_PRIVATE_EXTERN", "YES"},
    {"GCC_SYMBOLS_PRIVATE_EXTERN", "YES"},
    {"MACH_O_TYPE", "mh_execute"},
    {"PACKAGE_TYPE", "com.apple.package-type.wrapper.application"},
    {"PRODUCT_BUNDLE_PACKAGE_TYPE", "APPL"},
    {"GENERATE_PKGINFO_FILE", "YES"},
    {"WRAPPER_EXTENSION", "app"},
    {"INSTALL_PATH", "$(LOCAL_APPS_DIR)"},
};

// An app with these settings of its own is an App Clip.
const Default AppClipDefaults[] = {
    {"SKIP_INSTALL", "YES"},
    {"PRODUCT_SPECIFIC_LDFLAGS", "-framework AppClip"},
    {"ASSETCATALOG_COMPILER_STANDALONE_ICON_BEHAVIOR", "none"},
    {"ENABLE_ON_DEMAND_RESOURCES", "NO"},
    {"SUPPORTS_ON_DEMAND_RESOURCES", "NO"},
};

const Default BundleDefaults[] = {
    {"GCC_INLINES_ARE_PRIVATE_EXTERN", "YES"},
    {"MACH_O_TYPE", "mh_bundle"},
    {"PACKAGE_TYPE", "com.apple.package-type.wrapper"},
    {"PRODUCT_BUNDLE_PACKAGE_TYPE", "BNDL"},
    {"WRAPPER_EXTENSION", "bundle"},
    {"STRIP_STYLE", "non-global"},
};

// Extensions and XPC services are programs in a wrapper, a test bundle is
// a loadable bundle with a test. Measured with -showBuildSettings.
const Default AppExtensionDefaults[] = {
    {"GCC_INLINES_ARE_PRIVATE_EXTERN", "YES"},
    {"MACH_O_TYPE", "mh_execute"},
    {"PACKAGE_TYPE", "com.apple.package-type.app-extension"},
    {"PRODUCT_BUNDLE_PACKAGE_TYPE", "XPC!"},
    {"WRAPPER_EXTENSION", "appex"},
    {"APPLICATION_EXTENSION_API_ONLY", "YES"},
    {"LD_ENTRY_POINT", "_NSExtensionMain"},
    {"STRIP_STYLE", "non-global"},
};

// Watch apps of watchOS 2: a program of the SDK, which runs the code of the
// extension in PlugIns.
const Default WatchStubDefaults[] = {
    {"PRODUCT_BINARY_SOURCE_PATH",
     "$(SDKROOT)/Library/Application Support/WatchKit/WK"},
    {"ENABLE_ON_DEMAND_RESOURCES", "NO"},
    {"ENABLE_DEBUG_DYLIB", "NO"},
};

// The iOS app without code that carries a watch app for the App Store. Xcode
// takes its program from the Messages application stub.
const Default WatchContainerDefaults[] = {
    {"PRODUCT_BINARY_SOURCE_PATH",
     "$(PLATFORM_DIR)/Library/Application Support/MessagesApplicationStub/"
     "MessagesApplicationStub"},
    {"ASSETCATALOG_COMPILER_APPICON_NAME", "MessagesApplicationStub"},
    {"EXCLUDED_ARCHS", "arm64e"},
    {"GENERATE_INFOPLIST_FILE", "YES"},
    {"ENABLE_DEBUG_DYLIB", "NO"},
};

// iMessage apps have no code either, their extension in PlugIns has it.
// Measured with -showBuildSettings and the build log.
const Default MessagesAppDefaults[] = {
    {"MESSAGES_APPLICATION_PRODUCT_BINARY_SOURCE_PATH",
     "$(PLATFORM_DIR)/Library/Application Support/MessagesApplicationStub/"
     "MessagesApplicationStub"},
    {"ASSETCATALOG_COMPILER_TARGET_STICKERS_ICON_ROLE", "host-app"},
    {"EXCLUDED_ARCHS", "arm64e"},
    {"ENABLE_DEBUG_DYLIB", "NO"},
};

const Default MessagesExtensionDefaults[] = {
    {"ASSETCATALOG_COMPILER_STANDALONE_ICON_BEHAVIOR", "default"},
    {"ASSETCATALOG_COMPILER_INCLUDE_STICKER_CONTENT", "YES"},
    {"ASSETCATALOG_COMPILER_TARGET_STICKERS_ICON_ROLE", "extension"},
};

// The code of a watch app of watchOS 2. Up to watchOS 5, arm64_32 and armv7k
// also need the main function of libWKExtensionMainLegacy.
const Default WatchExtensionDefaults[] = {
    {"LD_ENTRY_POINT", "_WKExtensionMain"},
    {"PRODUCT_SPECIFIC_LDFLAGS",
     "$(__WKMAIN_$(__WKMAIN$(__WKMAIN_VERSION:identifier))) "
     "-framework WatchKit"},
    // An identifier cannot start with a digit.
    {"__WKMAIN_VERSION", "_$(WATCHOS_DEPLOYMENT_TARGET)"},
    {"ENABLE_ON_DEMAND_RESOURCES", "NO"},
    {"__WKMAIN_legacy", "-lWKExtensionMainLegacy"},
    {"__WKMAIN_2_0", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_2_1", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_2_2", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_3_0", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_3_1", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_3_2", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_4_0", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_4_1", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_4_2", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_4_3", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_5_0", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_5_1", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_5_2", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_5_3", "$(__WKMAIN_ARCH_$(CURRENT_ARCH))"},
    {"__WKMAIN_ARCH_armv7k", "legacy"},
    {"__WKMAIN_ARCH_arm64_32", "legacy"},
};

const Default ExtensionKitDefaults[] = {
    {"GCC_INLINES_ARE_PRIVATE_EXTERN", "YES"},
    {"MACH_O_TYPE", "mh_execute"},
    {"PACKAGE_TYPE", "com.apple.package-type.extensionkit-extension"},
    {"PRODUCT_BUNDLE_PACKAGE_TYPE", "XPC!"},
    {"WRAPPER_EXTENSION", "appex"},
    {"APPLICATION_EXTENSION_API_ONLY", "YES"},
    {"LD_ENTRY_POINT", "_NSExtensionMain"},
    {"STRIP_STYLE", "non-global"},
};

const Default XPCServiceDefaults[] = {
    {"GCC_INLINES_ARE_PRIVATE_EXTERN", "YES"},
    {"MACH_O_TYPE", "mh_execute"},
    {"PACKAGE_TYPE", "com.apple.package-type.xpc-service"},
    {"PRODUCT_BUNDLE_PACKAGE_TYPE", "XPC!"},
    {"WRAPPER_EXTENSION", "xpc"},
    {"STRIP_STYLE", "non-global"},
};

const Default UnitTestDefaults[] = {
    {"GCC_INLINES_ARE_PRIVATE_EXTERN", "YES"},
    {"MACH_O_TYPE", "mh_bundle"},
    {"PACKAGE_TYPE", "com.apple.package-type.bundle.unit-test"},
    {"PRODUCT_BUNDLE_PACKAGE_TYPE", "BNDL"},
    {"WRAPPER_EXTENSION", "xctest"},
    {"ENABLE_TESTING_SEARCH_PATHS", "YES"},
    {"PRODUCT_SPECIFIC_LDFLAGS",
     "-Xlinker -needed_framework -Xlinker XCTest -framework XCTest"},
    {"STRIP_STYLE", "non-global"},
};

// The folders of a bundle relative to it, which build settings of projects
// refer to (TEST_HOST). A shallow bundle has none of the Contents/ ones.
const Default DeepBundleFolderDefaults[] = {
    {"BUNDLE_FORMAT", "deep"},
    {"BUNDLE_CONTENTS_FOLDER_PATH", "Contents/"},
    {"BUNDLE_EXECUTABLE_FOLDER_PATH", "Contents/MacOS"},
};

const Default ShallowBundleFolderDefaults[] = {
    {"BUNDLE_FORMAT", "shallow"},
};

const Default BundleFolderDefaults[] = {
    {"BUNDLE_EXTENSIONS_FOLDER_PATH",
     "$(BUNDLE_CONTENTS_FOLDER_PATH)Extensions"},
    {"BUNDLE_FRAMEWORKS_FOLDER_PATH",
     "$(BUNDLE_CONTENTS_FOLDER_PATH)Frameworks"},
    {"BUNDLE_PLUGINS_FOLDER_PATH", "$(BUNDLE_CONTENTS_FOLDER_PATH)PlugIns"},
    {"BUNDLE_PRIVATE_HEADERS_FOLDER_PATH",
     "$(BUNDLE_CONTENTS_FOLDER_PATH)PrivateHeaders"},
    {"BUNDLE_PUBLIC_HEADERS_FOLDER_PATH",
     "$(BUNDLE_CONTENTS_FOLDER_PATH)Headers"},
};

#define DEFAULTS(array) array, sizeof(array) / sizeof(array[0])
#define NO_DEFAULTS nullptr, 0

const ProductType ProductTypes[] = {
    {"com.apple.product-type.tool", 0, DEFAULTS(ToolDefaults), nullptr},
    {"com.apple.product-type.library.static", 0,
     DEFAULTS(StaticLibraryDefaults), nullptr},
    {"com.apple.product-type.objfile", 0, DEFAULTS(ObjectFileDefaults),
     nullptr},
    {"com.apple.product-type.library.dynamic", DYLIB,
     DEFAULTS(DynamicLibraryDefaults), nullptr},
    {"com.apple.product-type.framework", WRAPPER | FRAMEWORK | DYLIB,
     DEFAULTS(FrameworkDefaults), nullptr},
    {"com.apple.product-type.framework.static", WRAPPER | FRAMEWORK,
     DEFAULTS(StaticFrameworkDefaults), nullptr},
    {"com.apple.product-type.application",
     WRAPPER | APPLICATION | NO_CATALYST,
     NO_DEFAULTS, nullptr},
    {"com.apple.product-type.application.on-demand-install-capable",
     WRAPPER | APPLICATION | NO_CATALYST, DEFAULTS(AppClipDefaults),
     "com.apple.developer.on-demand-install-capable"},
    {"com.apple.product-type.bundle", WRAPPER, DEFAULTS(BundleDefaults),
     nullptr},
    {"com.apple.product-type.app-extension",
     WRAPPER | NO_CATALYST | EXTENSION, NO_DEFAULTS, nullptr},
    {"com.apple.product-type.application.messages",
     WRAPPER | APPLICATION | NO_CATALYST, DEFAULTS(MessagesAppDefaults),
     nullptr},
    {"com.apple.product-type.app-extension.messages",
     WRAPPER | NO_CATALYST | EXTENSION, DEFAULTS(MessagesExtensionDefaults),
     nullptr},
    {"com.apple.product-type.application.watchapp2",
     WRAPPER | APPLICATION | NO_CATALYST, DEFAULTS(WatchStubDefaults),
     nullptr},
    {"com.apple.product-type.application.watchapp2-container",
     WRAPPER | APPLICATION | NO_CATALYST, DEFAULTS(WatchContainerDefaults),
     nullptr},
    {"com.apple.product-type.watchkit2-extension",
     WRAPPER | NO_CATALYST | EXTENSION, DEFAULTS(WatchExtensionDefaults),
     nullptr},
    {"com.apple.product-type.extensionkit-extension", WRAPPER | NO_CATALYST,
     DEFAULTS(ExtensionKitDefaults), nullptr},
    {"com.apple.product-type.xpc-service", WRAPPER,
     DEFAULTS(XPCServiceDefaults), nullptr},
    {UnitTestProductType, WRAPPER, DEFAULTS(UnitTestDefaults), nullptr},
};

#undef DEFAULTS
#undef NO_DEFAULTS

const ProductExtras Extras[] = {
    {"com.apple.product-type.application.messages",
     "MESSAGES_APPLICATION_PRODUCT_BINARY_SOURCE_PATH",
     "MessagesApplicationStub", nullptr, "MessagesApplicationSupport",
     nullptr, nullptr,
     {"LSApplicationLaunchProhibited", nullptr}, nullptr, nullptr},
    {"com.apple.product-type.application.watchapp2",
     "PRODUCT_BINARY_SOURCE_PATH", "WK", "_WatchKitStub", "WatchKitSupport2",
     nullptr, nullptr, {"WKWatchKitApp", nullptr}, nullptr, nullptr},
    {"com.apple.product-type.application.watchapp2-container",
     "PRODUCT_BINARY_SOURCE_PATH", nullptr, nullptr, nullptr,
     "MessagesApplicationStub.xcassets", "MessagesApplicationStub",
     {"ITSWatchOnlyContainer", "LSApplicationLaunchProhibited"}, nullptr,
     nullptr},
    {"com.apple.product-type.watchkit2-extension", nullptr, nullptr, nullptr,
     nullptr,
     nullptr, nullptr, {nullptr, nullptr}, "9.2",
     "WatchKit extensions are no longer supported. Migrate your WatchKit "
     "extension to a single-target watchOS app."},
};

template <size_t count>
void pushAll(const Default (&defaults)[count], settings::Table &table) {
  for (const Default &entry : defaults)
    table.push(entry.name, entry.value);
}

void pushAll(const Default *defaults, size_t count, settings::Table &table) {
  for (size_t i = 0; i < count; ++i)
    table.push(defaults[i].name, defaults[i].value);
}

const ProductType *findProductType(const std::string &identifier) {
  for (const ProductType &type : ProductTypes) {
    if (identifier == type.identifier)
      return &type;
  }

  return nullptr;
}

std::string toIdentifierPart(const std::string &name) {
  std::string out = name;

  for (char &c : out) {
    if (c == '.')
      c = '_';
  }

  return out;
}

} // unnamed namespace

void pushDefaults(settings::Table &table) {
  pushAll(Defaults, table);
  pushAll(FlagDefaults, table);

  // -showBuildSettings prints NO, but Apple's log has -Wshorten-64-to-32
  // for x86_64 and arm64 and -Wno-shorten-64-to-32 for arm64e: a default
  // for these architectures only.
  table.push("GCC_WARN_64_TO_32_BIT_CONVERSION", "NO");

  for (const char *arch : {"x86_64", "arm64"}) {
    settings::Assignment assignment;
    assignment.name = "GCC_WARN_64_TO_32_BIT_CONVERSION";
    assignment.conditions.push_back(settings::Condition{"arch", arch});
    assignment.value = "YES";
    table.push(assignment);
  }
}

std::string getSwiftLanguageVersion(const std::string &setting) {
  if (setting.find_first_not_of("0123456789.") != std::string::npos)
    return std::string();

  const size_t dot = setting.find('.');
  const std::string major = setting.substr(0, dot);

  if (major == "5" || major == "6")
    return major;

  if (major != "4")
    return std::string();

  const bool minor2 = dot != std::string::npos &&
                      setting.compare(dot + 1, std::string::npos, "2") >= 0;
  return minor2 ? "4.2" : "4";
}

bool isSupportedProductType(const std::string &productType) {
  return findProductType(productType) != nullptr;
}

bool isApplication(const std::string &productType) {
  const ProductType *type = findProductType(productType);
  return type && (type->traits & APPLICATION);
}

const ProductExtras *getProductExtras(const std::string &productType) {
  for (const ProductExtras &extras : Extras) {
    if (productType == extras.identifier)
      return &extras;
  }

  return nullptr;
}

const char *getDefaultEntitlement(const std::string &productType) {
  const ProductType *type = findProductType(productType);
  return type ? type->entitlement : nullptr;
}

bool supportsCatalystByDefault(const std::string &productType) {
  const ProductType *type = findProductType(productType);
  return type && !(type->traits & NO_CATALYST);
}

void pushProductTypeDefaults(const std::string &productType,
                             const sdk::Platform &platform,
                             const std::string *projectInstallPath,
                             settings::Table &table) {
  if (productType.empty()) {
    table.push("CODE_SIGNING_ALLOWED", "NO");
  } else {
    pushAll(ProductDefaults, table);

    if (std::string(platform.name) == "macosx")
      pushAll(DeepBundleFolderDefaults, table);
    else
      pushAll(ShallowBundleFolderDefaults, table);

    pushAll(BundleFolderDefaults, table);

    // Targets of macOS have no default (measured with Xcode 27.3).
    const std::string name = platform.name;

    if (*platform.variant || name == "iphoneos" || name == "iphonesimulator")
      table.push("SUPPORTS_MACCATALYST",
                 supportsCatalystByDefault(productType) ? "YES" : "NO");
  }

  if (const ProductType *type = findProductType(productType)) {
    if (type->traits & WRAPPER) {
      if (std::string(platform.name) != "macosx")
        table.push("SHALLOW_BUNDLE", "YES");

      pushAll(WrapperDefaults, table);

      if (type->traits & FRAMEWORK)
        pushAll(FrameworkLayoutDefaults, table);
    }

    if (type->traits & APPLICATION)
      pushAll(ApplicationDefaults, table);

    if (type->traits & EXTENSION)
      pushAll(AppExtensionDefaults, table);

    if (type->traits & DYLIB)
      pushAll(DylibDefaults, table);

    pushAll(type->own, type->ownCount, table);

    // A Mac Catalyst app also finds frameworks next to Contents/MacOS.
    if (*platform.variant && (type->traits & APPLICATION))
      table.push("LD_RUNPATH_SEARCH_PATHS", "@loader_path/../Frameworks");

    if (productType == UnitTestProductType)
      table.push("LD_RUNPATH_SEARCH_PATHS",
                 std::string("$(inherited) @loader_path/") +
                     (std::string(platform.name) == "macosx" ? "../" : "") +
                     "Frameworks");
  }

  // Measured: an aggregate target and a bundle without INSTALL_PATH are
  // not installed, a bundle with INSTALL_PATH is; a tool and a static
  // library with an empty INSTALL_PATH are not installed.
  if (projectInstallPath ? projectInstallPath->empty()
                         : !table.isDefined("INSTALL_PATH"))
    table.push("SKIP_INSTALL", "YES");
}

const sdk::Platform *getPlatform(const settings::Table &table) {
  if (table.isYes("IS_MACCATALYST"))
    return &sdk::getCatalystPlatform();

  return sdk::findPlatform(table.get("PLATFORM_NAME"));
}

void pushPlatformDefaults(const sdk::Platform &platform,
                          const std::string &sdkVersion,
                          settings::Table &table) {
  table.push("PLATFORM_NAME", platform.name);
  table.push("PLATFORM_DISPLAY_NAME", platform.displayName);
  table.push("PLATFORM_FAMILY_NAME", platform.familyName);
  table.push("PLATFORM_PREFERRED_ARCH", platform.preferredArch);

  // macOS has no EFFECTIVE_PLATFORM_NAME; $(EFFECTIVE_PLATFORM_NAME) is
  // empty there.
  if (*platform.effectiveName)
    table.push("EFFECTIVE_PLATFORM_NAME", platform.effectiveName);

  table.push("DEPLOYMENT_TARGET_SETTING_NAME", platform.deploymentSetting);
  table.push(platform.deploymentSetting, sdkVersion);
  table.push("SWIFT_PLATFORM_TARGET_PREFIX", platform.tripleSystem);
  table.push("LLVM_TARGET_TRIPLE_VENDOR", "apple");
  table.push("LLVM_TARGET_TRIPLE_OS_VERSION",
             "$(SWIFT_PLATFORM_TARGET_PREFIX)"
             "$($(DEPLOYMENT_TARGET_SETTING_NAME))");

  if (*platform.tripleEnvironment)
    table.push("LLVM_TARGET_TRIPLE_SUFFIX",
               std::string("-") + platform.tripleEnvironment);

  table.push("ARCHS_STANDARD", platform.archsStandard);
  table.push("ARCHS_STANDARD_64_BIT", platform.archsStandard);
  table.push("ARCHS_STANDARD_INCLUDING_64_BIT", platform.archsStandard);

  if (*platform.archs32Bit)
    table.push("ARCHS_STANDARD_32_BIT", platform.archs32Bit);

  table.push("ARCHS_STANDARD_32_64_BIT", platform.archs32And64Bit);
  table.push("VALID_ARCHS", platform.validArchs);
  table.push("SUPPORTED_PLATFORMS", platform.supportedPlatforms);

  if (std::string(platform.name) == "macosx") {
    table.push("CODE_SIGN_IDENTITY", "-");
    table.push("IS_MACCATALYST", *platform.variant ? "YES" : "NO");

    if (*platform.variant) {
      table.push("DERIVE_MACCATALYST_PRODUCT_BUNDLE_IDENTIFIER", "NO");
      table.push("ENABLE_HARDENED_RUNTIME", "YES");
      table.push("SHALLOW_BUNDLE_TRIPLE", "ios-macabi");
      table.push("SYSTEM_PREFIX", "/System/iOSSupport");
      table.push("TARGETED_DEVICE_FAMILY", "2");
    }

    return;
  }

  // Simulators sign ad hoc, as the DefaultProperties of their SDKs say.
  // Measured for the four simulators with -showBuildSettings: also the
  // Objective-C settings.
  if (std::string(platform.tripleEnvironment) == "simulator") {
    table.push("AD_HOC_CODE_SIGNING_ALLOWED", "YES");
    table.push("CODE_SIGN_IDENTITY", "-");
    table.push("GCC_OBJC_LEGACY_DISPATCH", "YES");
    table.push("OBJC_ABI_VERSION", "2");
  } else {
    // Measured for iphoneos; the other devices are taken to be the same.
    table.push("AD_HOC_CODE_SIGNING_ALLOWED", "NO");
    table.push("CODE_SIGN_IDENTITY", "Apple Development");
  }

  // The iPhone; measured for iphoneos.
  if (std::string(platform.familyName) == "iOS")
    table.push("TARGETED_DEVICE_FAMILY", "1");

  table.push("DEAD_CODE_STRIPPING", "YES");
  table.push("DEBUG_INFORMATION_FORMAT", "dwarf-with-dsym");
  table.push("INFOPLIST_OUTPUT_FORMAT", "binary");
  table.push("PLIST_FILE_OUTPUT_FORMAT", "binary");
  table.push("STRINGS_FILE_OUTPUT_ENCODING", "binary");
}

void pushCatalystSettings(const sdk::SDK &sdk, settings::Table &table) {
  const sdk::CatalystSupport &support = sdk.catalyst;
  std::string target = table.get("IPHONEOS_DEPLOYMENT_TARGET");

  if (target.empty())
    target = support.defaultTarget;

  if (!sdk::isVersionAtLeast(target, support.minimumTarget))
    target = support.minimumTarget;
  else if (!sdk::isVersionAtLeast(support.maximumTarget, target))
    target = support.defaultTarget;

  table.push("IPHONEOS_DEPLOYMENT_TARGET", target);

  // The map has no entry for most patch releases and for some minor ones
  // (13.7, 16.7); Xcode takes the macOS version of the oldest iOS then.
  auto found = support.macOSVersions.find(
      target.find('.') == std::string::npos ? target + ".0" : target);

  if (found == support.macOSVersions.end())
    found = support.macOSVersions.find(support.minimumTarget);

  if (found != support.macOSVersions.end())
    table.push("MACOSX_DEPLOYMENT_TARGET", found->second);

  table.push("SYSTEM_HEADER_SEARCH_PATHS",
             "$(inherited) $(SDKROOT)$(SYSTEM_PREFIX)/usr/include");
  table.push("SYSTEM_FRAMEWORK_SEARCH_PATHS",
             "$(inherited) "
             "$(SDKROOT)$(SYSTEM_PREFIX)/System/Library/Frameworks "
             "$(SDKROOT)$(SYSTEM_PREFIX)/System/Library/SubFrameworks");
  table.push("LIBRARY_SEARCH_PATHS",
             "$(inherited) $(SDKROOT)$(SYSTEM_PREFIX)/usr/lib");

  const std::string identifier = table.get("PRODUCT_BUNDLE_IDENTIFIER");

  if (table.isYes("DERIVE_MACCATALYST_PRODUCT_BUNDLE_IDENTIFIER") &&
      !identifier.empty() && !util::startsWith(identifier, "maccatalyst."))
    table.push("PRODUCT_BUNDLE_IDENTIFIER",
               "maccatalyst." + settings::escapeValue(identifier));
}

void pushImplicitSettings(settings::Table &table) {
  if (!table.isYes("ENABLE_DEFAULT_HEADER_SEARCH_PATHS"))
    return;

  // Xcode puts the directory of the products and its include directory in
  // front of whatever a project sets, also when it does not use
  // $(inherited) (measured with searchpaths), and keeps the space after it
  // when the rest is empty.
  table.push("HEADER_SEARCH_PATHS",
             "$(BUILT_PRODUCTS_DIR)/include $(inherited)");
  table.push("FRAMEWORK_SEARCH_PATHS", "$(BUILT_PRODUCTS_DIR) $(inherited)");
  table.push("LIBRARY_SEARCH_PATHS", "$(BUILT_PRODUCTS_DIR) $(inherited)");

  if (table.isDefined("SWIFT_INCLUDE_PATHS"))
    table.push("SWIFT_INCLUDE_PATHS", "$(BUILT_PRODUCTS_DIR) $(inherited)");
}

void pushSDKSettings(const sdk::SDK &sdk, settings::Table &table) {
  const std::string path = settings::escapeValue(sdk.path);
  table.push("SDKROOT", path);
  table.push("SDK_DIR", path);
  table.push("SDK_NAME", sdk.canonicalName);
  table.push("SDK_NAMES", sdk.canonicalName);
  table.push("SDK_VERSION", sdk.version);
  table.push("SDK_VERSION_ACTUAL", sdk::formatVersionNumber(sdk.version, 3));
  table.push("SDK_VERSION_MAJOR", sdk::formatVersionNumber(sdk.version, 1));
  table.push("SDK_VERSION_MINOR", sdk::formatVersionNumber(sdk.version, 2));

  if (!sdk.productBuildVersion.empty()) {
    table.push("SDK_PRODUCT_BUILD_VERSION", sdk.productBuildVersion);
    // The platform of an SDK in Xcode has the same build.
    table.push("PLATFORM_PRODUCT_BUILD_VERSION", sdk.productBuildVersion);
  }

  if (sdk.platform)
    table.push(std::string("SDK_DIR_") + sdk.platform->name, path);

  table.push("SDK_DIR_" + toIdentifierPart(sdk.canonicalName), path);

  // Only an SDK in the layout of Xcode is in a platform directory, which
  // has XCTest.
  const size_t platform = sdk.path.find(".platform/Developer/SDKs/");

  if (platform != std::string::npos)
    table.push("PLATFORM_DIR",
               settings::escapeValue(sdk.path.substr(0, platform + 9)));
}

} // namespace build
