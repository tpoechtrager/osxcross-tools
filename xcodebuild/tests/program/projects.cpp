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



// -list, -list -json and -showBuildSettings for the hand-written test
// projects. The expected values are those that Apple's xcodebuild 26.6
// printed for the same projects (with the paths of the Mac replaced by the
// directory of the project). The projects with a test file of their own
// (xcconfig, ios-app, schemes, workspace) are not here.

#include <map>
#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/settings.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<std::string> Names;

struct ListCase {
  const char *project;
  Names targets;
  Names configurations;
  const char *defaultConfiguration;
  Names schemes;
};

std::string section(const char *title, const Names &names) {
  std::string text = std::string("    ") + title + ":\n";

  for (const std::string &name : names)
    text += "        " + name + "\n";

  return text + "\n";
}

std::string jsonArray(const Names &names, const std::string &indent) {
  std::string text = "[\n";

  for (size_t i = 0; i < names.size(); ++i)
    text += indent + "  \"" + names[i] + "\"" +
            (i + 1 < names.size() ? "," : "") + "\n";

  return text + indent + "]";
}

std::string getList(const ListCase &c) {
  return std::string("Command line invocation:\n    ") +
         harness::xcodebuildPath() + " -project " + c.project +
         ".xcodeproj -list\n\n"
         "Information about project \"" + c.project + "\":\n" +
         section("Targets", c.targets) +
         section("Build Configurations", c.configurations) +
         "    If no build configuration is specified and -scheme is not "
         "passed then \"" + c.defaultConfiguration + "\" is used.\n\n" +
         section("Schemes", c.schemes);
}

std::string getListJSON(const ListCase &c) {
  return std::string("{\n  \"project\" : {\n    \"configurations\" : ") +
         jsonArray(c.configurations, "    ") + ",\n    \"name\" : \"" +
         c.project + "\",\n    \"schemes\" : " + jsonArray(c.schemes, "    ") +
         ",\n    \"targets\" : " + jsonArray(c.targets, "    ") +
         "\n  }\n}\n";
}

// Settings of one target and configuration, as "NAME=value" pairs.
typedef std::map<std::string, std::string> Values;

void checkSettings(const std::string &project, const std::string &target,
                   const std::string &configuration, const Values &expected) {
  const harness::SettingsResult result = harness::showBuildSettings(
      project, {"-project", project + ".xcodeproj", "-target", target,
                "-configuration", configuration});
  REQUIRE(result.run.exitCode == 0);
  const std::string dir = harness::projectDir(project);

  for (const auto &value : expected) {
    std::string text = value.second;

    // "<dir>" stands for the directory of the project.
    for (size_t at = text.find("<dir>"); at != std::string::npos;
         at = text.find("<dir>", at + dir.size()))
      text.replace(at, 5, dir);

    ut::Context context(project + " " + target + " " + configuration + " " +
                        value.first);
    CHECK_EQ(result.get(target, value.first), text);
  }
}

} // unnamed namespace

TEST("-list and -list -json of the test projects") {
  const Names release = {"Debug", "Release"};
  const std::vector<ListCase> cases = {
      {"app", {"app"}, release, "Release", {"app"}},
      {"bundle", {"Plugin"}, release, "Release", {"Plugin"}},
      {"configs", {"configs"}, {"Debug", "Release", "Staging"}, "Staging",
       {"configs"}},
      {"cxx-tool", {"cxx-tool"}, release, "Release", {"cxx-tool"}},
      {"dylib", {"dyn"}, release, "Release", {"dyn"}},
      {"framework", {"MyFW"}, release, "Release", {"MyFW"}},
      {"header-maps", {"HM"}, release, "Release", {"HM"}},
      {"header-maps-subdir", {"HM"}, release, "Release", {"HM"}},
      {"multi-target", {"Util", "Core", "App"}, release, "Release",
       {"App", "Core", "Util"}},
      {"objc-tool", {"objc-tool"}, release, "Release", {"objc-tool"}},
      {"settings-order", {"settings-order"}, release, "Release",
       {"settings-order"}},
      {"static-lib", {"mylib"}, release, "Release", {"mylib"}},
      {"tool", {"tool"}, release, "Release", {"tool"}},
      {"xcconfig", {"xcconfig"}, release, "Release", {"xcconfig"}},
  };

  for (const ListCase &c : cases) {
    ut::Context context(c.project);
    ut::RunResult result = harness::runXcodebuild(
        {"-project", std::string(c.project) + ".xcodeproj", "-list"},
        harness::projectDir(c.project));
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.out, getList(c));

    result = harness::runXcodebuild(
        {"-project", std::string(c.project) + ".xcodeproj", "-list", "-json"},
        harness::projectDir(c.project));
    CHECK_EQ(result.out, getListJSON(c));
  }
}

TEST("the settings of an application") {
  checkSettings("app", "app", "Debug",
                {{"WRAPPER_NAME", "app.app"},
                 {"WRAPPER_EXTENSION", "app"},
                 {"FULL_PRODUCT_NAME", "app.app"},
                 {"CONTENTS_FOLDER_PATH", "app.app/Contents"},
                 {"EXECUTABLE_PATH", "app.app/Contents/MacOS/app"},
                 {"INFOPLIST_PATH", "app.app/Contents/Info.plist"},
                 {"INSTALL_PATH", "/Applications"},
                 {"MACH_O_TYPE", "mh_execute"},
                 {"PRODUCT_BUNDLE_IDENTIFIER", "org.example.app"},
                 {"CODE_SIGN_ENTITLEMENTS", "app.entitlements"},
                 {"PUBLIC_HEADERS_FOLDER_PATH",
                  "app.app/Contents/Headers"},
                 {"STRIP_STYLE", "all"},
                 {"GCC_PREPROCESSOR_DEFINITIONS", "DEBUG=1 "}});
}

TEST("the settings of a bundle") {
  checkSettings("bundle", "Plugin", "Debug",
                {{"WRAPPER_NAME", "Plugin.bundle"},
                 {"WRAPPER_EXTENSION", "bundle"},
                 {"EXECUTABLE_PATH", "Plugin.bundle/Contents/MacOS/Plugin"},
                 {"INSTALL_PATH", "/Library/Bundles"},
                 {"MACH_O_TYPE", "mh_bundle"},
                 {"STRIP_STYLE", "non-global"},
                 {"PRODUCT_BUNDLE_IDENTIFIER", "org.example.Plugin"}});
}

TEST("the settings of a dynamic library") {
  checkSettings("dylib", "dyn", "Debug",
                {{"PRODUCT_NAME", "dyn"},
                 {"EXECUTABLE_NAME", "libdyn.dylib"},
                 {"FULL_PRODUCT_NAME", "libdyn.dylib"},
                 {"MACH_O_TYPE", "mh_dylib"},
                 {"INSTALL_PATH", "/usr/local/lib"},
                 {"DYLIB_INSTALL_NAME_BASE", "@rpath"},
                 {"LD_DYLIB_INSTALL_NAME", "@rpath/libdyn.dylib"},
                 {"DYLIB_CURRENT_VERSION", "1.2.3"},
                 {"DYLIB_COMPATIBILITY_VERSION", "1"},
                 {"SKIP_INSTALL", "YES"},
                 {"STRIP_STYLE", "debugging"},
                 {"PUBLIC_HEADERS_FOLDER_PATH", "/usr/local/include"}});
}

TEST("the settings of a framework") {
  checkSettings("framework", "MyFW", "Debug",
                {{"WRAPPER_NAME", "MyFW.framework"},
                 {"CONTENTS_FOLDER_PATH", "MyFW.framework/Versions/A"},
                 {"VERSIONS_FOLDER_PATH", "MyFW.framework/Versions"},
                 {"EXECUTABLE_PATH", "MyFW.framework/Versions/A/MyFW"},
                 {"INFOPLIST_PATH",
                  "MyFW.framework/Versions/A/Resources/Info.plist"},
                 {"INSTALL_PATH", "/Library/Frameworks"},
                 {"LD_DYLIB_INSTALL_NAME",
                  "@rpath/MyFW.framework/Versions/A/MyFW"},
                 {"PUBLIC_HEADERS_FOLDER_PATH",
                  "MyFW.framework/Versions/A/Headers"},
                 {"DEFINES_MODULE", "YES"},
                 {"CURRENT_PROJECT_VERSION", "1"},
                 {"SKIP_INSTALL", "YES"}});
}

TEST("the settings of a static library, a tool and C++ and Objective-C") {
  checkSettings("static-lib", "mylib", "Debug",
                {{"EXECUTABLE_NAME", "libmylib.a"},
                 {"MACH_O_TYPE", "staticlib"},
                 {"INSTALL_PATH", "/usr/local/lib"},
                 {"PUBLIC_HEADERS_FOLDER_PATH", "include/mylib"},
                 {"CODE_SIGNING_ALLOWED", "NO"},
                 {"STRIP_STYLE", "debugging"},
                 {"SKIP_INSTALL", "YES"}});
  checkSettings("tool", "tool", "Debug",
                {{"EXECUTABLE_PATH", "tool"},
                 {"MACH_O_TYPE", "mh_execute"},
                 {"INSTALL_PATH", "/usr/local/bin"},
                 {"MACOSX_DEPLOYMENT_TARGET", "11.0"}});
  checkSettings("cxx-tool", "cxx-tool", "Debug",
                {{"CLANG_CXX_LANGUAGE_STANDARD", "gnu++17"},
                 {"CLANG_CXX_LIBRARY", "libc++"},
                 {"GCC_C_LANGUAGE_STANDARD", "gnu11"}});
  checkSettings("objc-tool", "objc-tool", "Debug",
                {{"EXECUTABLE_PATH", "objc-tool"},
                 {"GCC_PREPROCESSOR_DEFINITIONS", "DEBUG=1 "}});
}

TEST("the settings of the third configuration") {
  // Staging is the default configuration of the project, sets another
  // PRODUCT_NAME and does not define DEBUG.
  checkSettings("configs", "configs", "Staging",
                {{"PRODUCT_NAME", "configs-staging"},
                 {"EXECUTABLE_PATH", "configs-staging"},
                 {"FULL_PRODUCT_NAME", "configs-staging"},
                 {"GCC_OPTIMIZATION_LEVEL", "2"},
                 {"GCC_PREPROCESSOR_DEFINITIONS", "CONFIG_NAME_STAGING=1 "},
                 {"CONFIGURATION", "Staging"},
                 {"CONFIGURATION_BUILD_DIR", "<dir>/build/Staging"}});
  checkSettings("configs", "configs", "Debug",
                {{"PRODUCT_NAME", "configs"},
                 {"GCC_OPTIMIZATION_LEVEL", "0"}});

  harness::SettingsResult result = harness::showBuildSettings(
      "configs", {"-project", "configs.xcodeproj", "-target", "configs"});
  CHECK_EQ(result.get("CONFIGURATION"), "Staging");
}

TEST("the settings of the multi-target project") {
  checkSettings("multi-target", "App", "Debug",
                {{"PRODUCT_NAME", "App"},
                 {"WRAPPER_NAME", "App.app"},
                 {"EXECUTABLE_PATH", "App.app/Contents/MacOS/App"}});
  checkSettings("multi-target", "Core", "Debug",
                {{"WRAPPER_NAME", "Core.framework"},
                 {"EXECUTABLE_PATH", "Core.framework/Versions/A/Core"},
                 {"DYLIB_INSTALL_NAME_BASE", "@rpath"},
                 // Not in Apple's output: no version settings are defined.
                 {"DYLIB_CURRENT_VERSION", "<undefined>"},
                 {"DYLIB_COMPATIBILITY_VERSION", "<undefined>"}});
  checkSettings("multi-target", "Util", "Debug",
                {{"EXECUTABLE_NAME", "libUtil.a"},
                 {"MACH_O_TYPE", "staticlib"}});
}

TEST("the settings of the header-maps projects") {
  for (const char *project : {"header-maps", "header-maps-subdir"}) {
    checkSettings(project, "HM", "Debug",
                  {{"WRAPPER_NAME", "HM.framework"},
                   {"USE_HEADERMAP", "YES"},
                   {"DYLIB_INSTALL_NAME_BASE", "@rpath"},
                   {"DYLIB_CURRENT_VERSION", "<undefined>"}});
  }
}
