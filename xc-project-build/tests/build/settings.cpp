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


// The build settings of a target (src/build/settings.h). Where a test uses
// the tool project, the expected values are those that Apple's xcodebuild
// 26.6 shows for it, with the paths of the Mac replaced.

#include <string>

#include "build/defaults.h"
#include "build/settings.h"
#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

project::Project readTestProject(const std::string &name,
                                 const std::string &file) {
  project::Project project;
  std::string error;
  REQUIRE(project::readProject(harness::projectDir(name) + "/" + file,
                               project, error));
  return project;
}

build::Request makeRequest() {
  build::Request request;
  request.user = "tester";
  request.home = "/home/tester";
  request.nativeArch = "x86_64";
  return request;
}

} // unnamed namespace

TEST("the settings of the tool project") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  build::Request request = makeRequest();
  request.configuration = "Debug";
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));

  const settings::Table &table = result.table;
  const std::string dir = harness::projectDir("tool");
  CHECK(result.haveSDK);
  CHECK_EQ(result.configuration, "Debug");
  CHECK_EQ(table.get("ACTION"), "build");
  CHECK_EQ(table.get("ARCHS"), "arm64 x86_64");
  CHECK_EQ(table.get("BUILT_PRODUCTS_DIR"), dir + "/build/Debug");
  CHECK_EQ(table.get("CODESIGNING_FOLDER_PATH"), dir + "/build/Debug/tool");
  CHECK_EQ(table.get("CONFIGURATION_TEMP_DIR"),
           dir + "/build/tool.build/Debug");
  CHECK_EQ(table.get("DSTROOT"), "/tmp/tool.dst");
  CHECK_EQ(table.get("EXECUTABLE_PATH"), "tool");
  CHECK_EQ(table.get("FRAMEWORK_SEARCH_PATHS"), dir + "/build/Debug ");
  CHECK_EQ(table.get("GCC_OPTIMIZATION_LEVEL"), "0");
  CHECK_EQ(table.get("GCC_PREPROCESSOR_DEFINITIONS"), "DEBUG=1 ");
  CHECK_EQ(table.get("HEADER_SEARCH_PATHS"), dir + "/build/Debug/include ");
  CHECK_EQ(table.get("INSTALL_DIR"), "/tmp/tool.dst/usr/local/bin");
  CHECK_EQ(table.get("LD_DEPENDENCY_INFO_FILE"),
           dir + "/build/tool.build/Debug/tool.build/Objects-normal/"
                 "undefined_arch/tool_dependency_info.dat");
  CHECK_EQ(table.get("LLVM_TARGET_TRIPLE_OS_VERSION"), "macos11.0");
  CHECK_EQ(table.get("MACH_O_TYPE"), "mh_execute");
  CHECK_EQ(table.get("PRODUCT_MODULE_NAME"), "tool");
  CHECK_EQ(table.get("SDK_PRODUCT_BUILD_VERSION"), "25F70");
  CHECK_EQ(table.get("PLATFORM_PRODUCT_BUILD_VERSION"), "25F70");
  CHECK_EQ(table.get("GCC_VERSION"), "com.apple.compilers.llvm.clang.1_0");
  CHECK_EQ(table.get("XCODE_VERSION_ACTUAL"), "2730");
  CHECK_EQ(table.get("XCODE_PRODUCT_BUILD_VERSION"), "27C47");
  CHECK_EQ(table.get("PROJECT_FILE_PATH"), dir + "/tool.xcodeproj");
  CHECK_EQ(table.get("SDKROOT"), harness::fakeSDKPath("macosx"));
  CHECK_EQ(table.get("SDK_DIR_macosx26_5"), harness::fakeSDKPath("macosx"));
  CHECK_EQ(table.get("SDK_VERSION_MAJOR"), "260000");
  CHECK_EQ(table.get("SHARED_PRECOMPS_DIR"),
           dir + "/build/SharedPrecompiledHeaders");
  CHECK_EQ(table.get("TARGET_TEMP_DIR"),
           dir + "/build/tool.build/Debug/tool.build");
  CHECK_EQ(table.get("VERSION_INFO_STRING"),
           "\"@(#)PROGRAM:tool  PROJECT:tool-\"");
  CHECK_EQ(table.get("WORKSPACE_DIR"), dir + "/tool.xcodeproj");
  CHECK_EQ(table.get("arch"), "undefined_arch");
  CHECK(table.isDefined("BUILD_STYLE"));
  CHECK(!table.isDefined("EFFECTIVE_PLATFORM_NAME"));
  CHECK(!table.isDefined("EXECUTABLE_PREFIX"));
}

TEST("the default configuration and an iOS SDK") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  build::Request request = makeRequest();
  request.overrides.push_back(std::make_pair("SDKROOT", "iphoneos26.5"));
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));

  const settings::Table &table = result.table;
  const std::string dir = harness::projectDir("tool");
  CHECK_EQ(result.configuration, "Release");
  CHECK_EQ(table.get("ARCHS"), "arm64");
  CHECK_EQ(table.get("BUILT_PRODUCTS_DIR"), dir + "/build/Release-iphoneos");
  CHECK_EQ(table.get("CODE_SIGN_IDENTITY"), "Apple Development");
  CHECK_EQ(table.get("DEBUG_INFORMATION_FORMAT"), "dwarf-with-dsym");
  CHECK_EQ(table.get("EFFECTIVE_PLATFORM_NAME"), "-iphoneos");
  CHECK_EQ(table.get("IPHONEOS_DEPLOYMENT_TARGET"), "26.5");
  CHECK_EQ(table.get("LLVM_TARGET_TRIPLE_OS_VERSION"), "ios26.5");
  CHECK_EQ(table.get("SUPPORTED_PLATFORMS"), "iphoneos iphonesimulator");
  CHECK_EQ(table.get("VALID_ARCHS"), "arm64 arm64e armv7 armv7s");
}

// Apple's xcodebuild has COLOR_DIAGNOSTICS = NO, also on a terminal; this
// one makes YES the default there (Request::colorDiagnostics). A value of
// the command line or the project wins either way.
TEST("the default of COLOR_DIAGNOSTICS") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  build::Request request = makeRequest();
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));
  CHECK_EQ(result.table.get("COLOR_DIAGNOSTICS"), "NO");

  request.colorDiagnostics = true;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));
  CHECK_EQ(result.table.get("COLOR_DIAGNOSTICS"), "YES");

  request.overrides.push_back(std::make_pair("COLOR_DIAGNOSTICS", "NO"));
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));
  CHECK_EQ(result.table.get("COLOR_DIAGNOSTICS"), "NO");
}

TEST("xcconfig files, the project, the target and the command line") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project =
      readTestProject("model", "Model.xcodeproj");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/extra.xcconfig",
                        "GCC_PREPROCESSOR_DEFINITIONS = $(inherited) EXTRA=1"
                        "\nPRODUCT_NAME = from-xcconfig\n"));
  build::Request request = makeRequest();
  request.configuration = "Debug";
  request.xcconfig = ut::tmpDir() + "/extra.xcconfig";
  // Measured: the file of -xcconfig overrides also the command line.
  request.overrides.push_back(
      std::make_pair("GCC_PREPROCESSOR_DEFINITIONS", "CLI=1 $(inherited)"));
  request.overrides.push_back(std::make_pair("PRODUCT_NAME", "from-cli"));
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("util"), request,
                              result, error));

  const settings::Table &table = result.table;
  CHECK_EQ(table.get("GCC_PREPROCESSOR_DEFINITIONS"),
           "CLI=1 DEBUG=1 MODEL=1 EXTRA=1");
  CHECK_EQ(table.get("PRODUCT_NAME"), "from-xcconfig");
  CHECK_EQ(table.get("EXECUTABLE_NAME"), "libfrom-xcconfig.a");
  CHECK_EQ(table.get("PRODUCT_TYPE"),
           "com.apple.product-type.library.static");
  CHECK(result.warnings.empty());
}

TEST("conditions on the configuration and the SDK") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  build::Request request = makeRequest();
  REQUIRE(ut::writeFile(ut::tmpDir() + "/extra.xcconfig",
                        "A[config=Debug] = debug\n"
                        "A[config=Release] = release\n"
                        "B[sdk=macosx*] = mac\n"
                        "B[sdk=iphoneos*] = ios\n"
                        "C[arch=x86_64] = intel\n"
                        "D[variant=normal] = normal\n"));
  request.xcconfig = ut::tmpDir() + "/extra.xcconfig";
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));
  CHECK_EQ(result.table.get("A"), "release");
  CHECK_EQ(result.table.get("B"), "mac");
  CHECK(!result.table.isDefined("C"));
  // Measured: -showBuildSettings has no variant for the conditions.
  CHECK(!result.table.isDefined("D"));
}

TEST("the order of conditional settings in a project file") {
  // Measured: the order in the file does not count, but that of the keys
  // with the conditions sorted as config, sdk, variant, arch.
  project::Project project = readTestProject("tool", "tool.xcodeproj");
  const std::string id =
      project.configurationLists.at(project.buildConfigurationList)
          .configurations.at(0);
  project::BuildConfiguration &config = project.buildConfigurations.at(id);

  for (const char *key :
       {"[variant=*]", "[sdk=*]", "[config=*]", "[arch=*]",
        "[sdk=*][variant=*]", "[config=*][variant=*]", "[arch=*][config=*]",
        "[arch=*][sdk=*]", "[config=*][sdk=*]", "[config=D*]",
        "[config=Debug]", ""})
    config.buildSettings.set(std::string("F") + key,
                             plist::makeString(std::string(key) +
                                               " $(inherited)"));

  build::Request request = makeRequest();
  request.configuration = config.name;
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));
  CHECK_EQ(result.table.get("F"),
           "[variant=*] [sdk=*][variant=*] [arch=*][sdk=*] [sdk=*] "
           "[config=Debug] [config=D*] [config=*][variant=*] "
           "[config=*][sdk=*] [arch=*][config=*] [config=*] [arch=*]  ");
}

TEST("the settings of DerivedData") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  build::Request request = makeRequest();
  request.configuration = "Debug";
  request.derivedDataPath = "/dd";
  request.activeArchOnly = true;
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));

  const settings::Table &table = result.table;
  CHECK_EQ(table.get("BUILT_PRODUCTS_DIR"), "/dd/Build/Products/Debug");
  CHECK_EQ(table.get("OBJROOT"), "/dd/Build/Intermediates.noindex");
  CHECK_EQ(table.get("SHARED_PRECOMPS_DIR"),
           "/dd/Build/Intermediates.noindex/PrecompiledHeaders");
  CHECK_EQ(table.get("TARGET_TEMP_DIR"),
           "/dd/Build/Intermediates.noindex/tool.build/Debug/tool.build");
  CHECK_EQ(table.get("UNINSTALLED_PRODUCTS_DIR"),
           "/dd/Build/Intermediates.noindex/UninstalledProducts");
  CHECK_EQ(table.get("ARCHS"), "x86_64");
  CHECK_EQ(table.get("ARCHS_BASE"), "x86_64");
}

TEST("the active architecture is one of ARCHS") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");

  // Measured with Xcode 27.3 and platform=macOS,arch=<native>.
  const struct {
    const char *native;
    const char *archs;
    const char *excluded;
    const char *result;
  } cases[] = {
      {"arm64", "x86_64 arm64", "", "arm64"},
      {"arm64", "x86_64", "", "x86_64"},
      {"arm64", "arm64 arm64e", "", "arm64"},
      {"arm64", "x86_64 arm64e", "", "arm64e"},
      {"arm64", "x86_64h x86_64", "", "x86_64"},
      {"arm64", "x86_64h i386", "", "x86_64h i386"},
      {"arm64", "x86_64 arm64", "arm64", "x86_64"},
      {"x86_64", "arm64 x86_64", "", "x86_64"},
      {"x86_64", "arm64", "", "arm64"},
  };

  for (const auto &test : cases) {
    build::Request request = makeRequest();
    request.configuration = "Debug";
    request.activeArchOnly = true;
    request.nativeArch = test.native;
    request.overrides.push_back(std::make_pair("ARCHS", test.archs));
    request.overrides.push_back(
        std::make_pair("VALID_ARCHS", "arm64 arm64e i386 x86_64 x86_64h"));
    request.overrides.push_back(
        std::make_pair("EXCLUDED_ARCHS", test.excluded));
    build::TargetSettings result;
    std::string error;
    REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                                result, error));
    CHECK_EQ(result.table.get("ARCHS"), test.result);
  }
}

TEST("previews need Swift code without optimization") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");

  // Measured with Xcode 27.3.
  const struct {
    const char *swiftVersion;
    const char *level;
    const char *result;
  } cases[] = {
      {"5.0", "-Onone", "YES"},
      {"5.0", "-O", "NO"},
      {"5.0", "", "NO"},
      {"", "-Onone", "NO"},
  };

  for (const auto &test : cases) {
    build::Request request = makeRequest();
    request.overrides.push_back(
        std::make_pair("SWIFT_VERSION", test.swiftVersion));
    request.overrides.push_back(
        std::make_pair("SWIFT_OPTIMIZATION_LEVEL", test.level));
    request.overrides.push_back(
        std::make_pair("ENABLE_PREVIEWS", "YES"));
    build::TargetSettings result;
    std::string error;
    REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                                result, error));
    CHECK_EQ(result.table.get("ENABLE_PREVIEWS"), test.result);
  }
}

TEST("a scheme of a device platform builds all architectures") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  build::Request request = makeRequest();
  request.configuration = "Debug";
  request.activeArchOnly = true;
  request.overrides.push_back(std::make_pair("SDKROOT", "iphoneos"));
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));
  CHECK_EQ(result.table.get("ONLY_ACTIVE_ARCH"), "YES");
  CHECK_EQ(result.table.get("ARCHS"), "arm64");
}

TEST("the name of a DerivedData directory") {
  CHECK_EQ(build::getDerivedDataName(
               "/Users/tester/oc-xcodebuild.noindex/projects/tool/"
               "tool.xcodeproj"),
           "tool-brzwmehcmhdublceixbsmjxlroyj");
}

TEST("a missing SDK is a warning") {
  ut::ScopedEnv path("PATH", "/nonexistent");
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  build::Request request = makeRequest();
  request.overrides.push_back(std::make_pair("SDKROOT", "iphoneos"));
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));
  CHECK(!result.haveSDK);
  REQUIRE(result.warnings.size() == 1u);
  CHECK_EQ(result.warnings[0], "SDK \"iphoneos\" cannot be located.");
  CHECK_EQ(result.table.get("SDKROOT"), "iphoneos");
  CHECK_EQ(result.table.get("PLATFORM_NAME"), "iphoneos");
}

TEST("a configuration that does not exist") {
  ut::ScopedEnv path("PATH", "/nonexistent");
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  build::Request request = makeRequest();
  request.configuration = "Profile";
  build::TargetSettings result;
  std::string error;
  CHECK(!build::makeSettings(project, *project.findTarget("tool"), request,
                             result, error));
  CHECK_EQ(error, "The project 'tool' does not contain a configuration "
                  "named 'Profile'.");
}

// The effect of settings that decide others, as in Apple's
// -showBuildSettings of generated projects.
TEST("settings that decide other settings") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  const auto make =
      [&](const std::vector<std::pair<std::string, std::string>> &overrides) {
        build::Request request = makeRequest();
        request.overrides = overrides;
        build::TargetSettings result;
        std::string error;
        REQUIRE(build::makeSettings(project, *project.findTarget("tool"),
                                    request, result, error));
        return result.table;
      };

  settings::Table table = make({{"ENABLE_TESTABILITY", "YES"},
                                {"GCC_SYMBOLS_PRIVATE_EXTERN", "YES"},
                                {"STRIP_INSTALLED_PRODUCT", "YES"}});
  CHECK_EQ(table.get("GCC_SYMBOLS_PRIVATE_EXTERN"), "NO");
  CHECK_EQ(table.get("STRIP_INSTALLED_PRODUCT"), "NO");
  CHECK_EQ(table.get("LD_EXPORT_GLOBAL_SYMBOLS"), "YES");

  table = make({{"ENABLE_UNDEFINED_BEHAVIOR_SANITIZER", "YES"},
                {"ENABLE_ADDRESS_SANITIZER", "YES"}});
  CHECK_CONTAINS(table.get("PER_ARCH_OBJECT_FILE_DIR"),
                 "/tool.build/Objects-normal-asan-ubsan/undefined_arch");

  table = make({{"ENABLE_ENHANCED_SECURITY", "YES"}});
  CHECK_EQ(table.get("ARCHS"), "arm64 x86_64 arm64e");
  table = make({{"ENABLE_ENHANCED_SECURITY", "YES"},
                {"ENABLE_POINTER_AUTHENTICATION", "NO"}});
  CHECK_EQ(table.get("ARCHS"), "arm64 x86_64");

  // The names are no patterns.
  table = make({{"EXCLUDED_ARCHS", "x86_64 arm64*"}});
  CHECK_EQ(table.get("ARCHS"), "arm64");
  table = make({{"EXCLUDED_ARCHS", "x86_64 arm64"}});
  CHECK(!table.isDefined("ARCHS"));

  table = make({{"ENABLE_DEFAULT_HEADER_SEARCH_PATHS", "NO"}});
  CHECK_EQ(table.get("HEADER_SEARCH_PATHS") +
               table.get("FRAMEWORK_SEARCH_PATHS") +
               table.get("LIBRARY_SEARCH_PATHS"),
           "");
}

TEST("a condition on the SDK decides about the default search paths") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  build::Request request = makeRequest();
  request.xcconfig = ut::tmpDir() + "/paths.xcconfig";
  REQUIRE(ut::writeFile(
      request.xcconfig,
      "ENABLE_DEFAULT_HEADER_SEARCH_PATHS[sdk=macosx*] = NO\n"));
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));
  CHECK_EQ(result.table.get("HEADER_SEARCH_PATHS"), "");
}

// The values are those of -showBuildSettings and of the commands of swiftc
// with Xcode 27.3 on a generated project.
TEST("the Swift language version") {
  struct Case {
    const char *setting;
    const char *version;
  };

  for (const Case &row :
       {Case{"4", "4"}, Case{"4.0", "4"}, Case{"4.1", "4"}, Case{"4.2", "4.2"},
        Case{"5", "5"}, Case{"5.0", "5"}, Case{"5.0.1", "5"},
        Case{"5.5", "5"}, Case{"6", "6"}, Case{"6.0", "6"}, Case{"6.2", "6"},
        Case{"", ""}, Case{"7", ""}, Case{"7.0", ""}, Case{"  5  ", ""},
        Case{"abc", ""}}) {
    ut::Context context(row.setting);
    CHECK_EQ(build::getSwiftLanguageVersion(row.setting), row.version);
  }
}

TEST("Swift settings that the build derives from others") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  const project::Project project = readTestProject("tool", "tool.xcodeproj");
  build::Request request = makeRequest();
  request.configuration = "Release";
  request.overrides.push_back(std::make_pair("ENABLE_TESTABILITY", "YES"));
  request.overrides.push_back(
      std::make_pair("SWIFT_ENABLE_TESTABILITY", "NO"));
  request.overrides.push_back(std::make_pair("SWIFT_VERSION", "5.0"));
  request.overrides.push_back(std::make_pair("SWIFT_INCLUDE_PATHS", "inc"));
  build::TargetSettings result;
  std::string error;
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));

  const std::string dir = harness::projectDir("tool");
  CHECK_EQ(result.table.get("SWIFT_ENABLE_TESTABILITY"), "YES");
  CHECK_EQ(result.table.get("EFFECTIVE_SWIFT_VERSION"), "5");
  CHECK_EQ(result.table.get("SWIFT_INCLUDE_PATHS"),
           dir + "/build/Release inc");
  CHECK_EQ(result.table.get("ALWAYS_EMBED_SWIFT_STANDARD_LIBRARIES"), "NO");

  // Without the other settings, the Swift ones stay undefined or as set.
  request.overrides.clear();
  request.overrides.push_back(
      std::make_pair("SWIFT_ENABLE_TESTABILITY", "YES"));
  request.overrides.push_back(std::make_pair("SWIFT_VERSION", "7"));
  REQUIRE(build::makeSettings(project, *project.findTarget("tool"), request,
                              result, error));
  CHECK_EQ(result.table.get("SWIFT_ENABLE_TESTABILITY"), "YES");
  CHECK(!result.table.isDefined("EFFECTIVE_SWIFT_VERSION"));
  CHECK(!result.table.isDefined("SWIFT_INCLUDE_PATHS"));
}
