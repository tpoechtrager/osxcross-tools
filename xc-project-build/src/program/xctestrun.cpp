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


#include "program/xctestrun.h"

#include <algorithm>
#include <set>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace program {
namespace {

const char *const UnitTestType = "com.apple.product-type.bundle.unit-test";
const char *const ApplicationType = "com.apple.product-type.application";

plist::Value makeStrings(const std::vector<std::string> &strings) {
  plist::Value array = plist::makeArray();

  for (const std::string &string : strings)
    array.append(plist::makeString(string));

  return array;
}

plist::Value makeStrings(const std::set<std::string> &strings) {
  return makeStrings(
      std::vector<std::string>(strings.begin(), strings.end()));
}

std::string getProductPath(const exec::Target &target) {
  return util::joinPath(target.table.get("TARGET_BUILD_DIR"),
                        target.table.get("FULL_PRODUCT_NAME"));
}

class Writer {
public:
  Writer(const Selection &selection,
         const std::vector<exec::Target> &targets)
      : selection(selection), targets(targets) {}

  bool write(const TestPlan &plan, std::vector<std::string> &warnings,
             std::string &error) {
    std::vector<std::pair<const project::Testable *, const exec::Target *>>
        tests;

    for (const project::Testable &testable : plan.targets) {
      const exec::Target *target = findTarget(testable);

      if (target && target->table.get("PRODUCT_TYPE") == UnitTestType)
        tests.push_back({&testable, target});
      else
        warnings.push_back("warning: '" + testable.blueprintName +
                           "' is not a unit test bundle of this build, the "
                           ".xctestrun file leaves it out");
    }

    // The products, also those that no test plan names.
    const settings::Table &first =
        tests.empty() ? targets.front().table : tests.front().second->table;

    if (first.get("PLATFORM_NAME") != "macosx") {
      warnings.push_back("warning: the .xctestrun file is only written for "
                         "macOS");
      return true;
    }

    root = first.get("BUILD_DIR");
    collectProducts();

    plist::Value info = plist::makeDict();
    info.set("ContainerName",
             plist::makeString(targets.front().projectName));
    info.set("SchemeName", plist::makeString(selection.scheme->name));
    plist::Value metadata = plist::makeDict();
    plist::Value file = plist::makeDict();

    // With a test plan, the targets are in its configurations.
    if (!plan.name.empty()) {
      plist::Value configurations = plist::makeArray();

      for (const TestConfiguration &config : plan.configurations) {
        plist::Value list = plist::makeArray();

        for (const auto &test : tests)
          list.append(describe(plan, config, *test.first, *test.second));

        plist::Value entry = plist::makeDict();
        entry.set("IsEnabled", plist::makeBoolean(true));
        entry.set("Name", plist::makeString(config.name));
        entry.set("TestTargets", list);
        configurations.append(entry);
      }

      metadata.set("FormatVersion", plist::makeInteger(2));
      file.set("ContainerInfo", info);
      file.set("TestConfigurations", configurations);
    } else {
      long long order = 0;

      for (const auto &test : tests) {
        plist::Value entry = describe(plan, plan.configurations.front(),
                                      *test.first, *test.second);
        entry.set("RunOrder", plist::makeInteger(order++));
        file.set(test.first->blueprintName, entry);
      }

      metadata.set("FormatVersion", plist::makeInteger(1));
      metadata.set("ContainerInfo", info);
    }

    file.set("__xctestrun_metadata__", metadata);

    // <scheme>[_<plan>]_<sdk>[-<architectures>].xctestrun
    std::string name = selection.scheme->name;

    if (!plan.name.empty())
      name += "_" + plan.name;

    name += "_" + first.get("SDK_NAME");

    if (!tests.empty()) {
      for (const std::string &arch : first.getList("ARCHS"))
        name += "-" + arch;
    }

    const std::string path = util::joinPath(root, name + ".xctestrun");

    if (!util::writeFile(path, util::toBytes(plist::writeXML(file)))) {
      error = "cannot write " + path;
      return false;
    }

    return true;
  }

private:
  const exec::Target *findTarget(const project::Testable &testable) const {
    std::string projectName =
        util::getBaseName(testable.referencedContainer.substr(
            testable.referencedContainer.find(':') + 1));
    projectName = projectName.substr(0, projectName.rfind('.'));

    for (const exec::Target &target : targets) {
      if (target.name == testable.blueprintName &&
          target.projectName == projectName)
        return &target;
    }

    return nullptr;
  }

  // A path below the directory of the file starts with __TESTROOT__.
  std::string relative(const std::string &path) const {
    return util::startsWith(path, root + "/")
               ? "__TESTROOT__" + path.substr(root.size())
               : path;
  }

  void collectProducts() {
    for (const exec::Target &target : targets) {
      const std::string type = target.table.get("PRODUCT_TYPE");

      if (type.empty())
        continue;

      const std::string id =
          target.table.get("PRODUCT_BUNDLE_IDENTIFIER");

      if (!id.empty())
        bundleIDs.insert(id);

      products.insert(relative(getProductPath(target)));
      builtDirs.insert(relative(target.table.get("BUILT_PRODUCTS_DIR")));

      if (type == ApplicationType)
        processes.insert(target.table.get("EXECUTABLE_NAME"));
    }
  }

  plist::Value describe(const TestPlan &plan,
                        const TestConfiguration &config,
                        const project::Testable &testable,
                        const exec::Target &target) const {
    const settings::Table &table = target.table;
    const std::string bundle = getProductPath(target);
    const std::string testHost = table.get("TEST_HOST");
    const size_t app = testHost.find(".app/");
    const bool hosted = app != std::string::npos;
    const std::string host =
        hosted ? testHost.substr(0, app + 4) : std::string();
    plist::Value entry = plist::makeDict();

    auto string = [&entry](const char *key, const std::string &value) {
      entry.set(key, plist::makeString(value));
    };
    auto boolean = [&entry](const char *key, bool value) {
      entry.set(key, plist::makeBoolean(value));
    };

    string("BlueprintName", testable.blueprintName);
    string("BlueprintProviderName", target.projectName);
    string("BlueprintProviderRelativePath",
           testable.referencedContainer.substr(
               testable.referencedContainer.find(':') + 1));
    entry.set("BundleIdentifiersForCrashReportEmphasis",
              makeStrings(bundleIDs));

    if (!plan.name.empty())
      string("ClangProfileDataDirectoryPath",
             "__DERIVEDDATA__/Build/ProfileData");

    entry.set("CommandLineArguments", makeStrings(config.arguments));
    entry.set("DefaultTestExecutionTimeAllowance", plist::makeInteger(600));
    entry.set("DependentProductPaths", makeStrings(products));
    entry.set("DiagnosticCollectionPolicy", plist::makeInteger(1));

    plist::Value environment = plist::makeDict();

    for (const auto &variable :
         {std::make_pair("APP_DISTRIBUTOR_ID_OVERRIDE",
                         "com.apple.AppStore"),
          std::make_pair("DYLD_INSERT_LIBRARIES", "/usr/lib/libRPAC.dylib"),
          std::make_pair("IDE_CHOSEN_LOGGING_METHOD", "1"),
          std::make_pair("OS_ACTIVITY_DT_MODE", "YES"),
          std::make_pair("PERFC_ENABLE_EXTENDED_DIAGNOSTIC_FORMAT", "1"),
          std::make_pair("PERFC_ENABLE_PROFILE_MODE", "1"),
          std::make_pair("PERFC_RESET_INSERT_LIBRARIES", "1"),
          std::make_pair("PERFC_SUPPRESS_SYSTEM_REPORTS", "1"),
          std::make_pair("SQLITE_ENABLE_THREAD_ASSERTIONS", "1"),
          std::make_pair("TERM", "dumb")})
      environment.set(variable.first, plist::makeString(variable.second));

    for (const auto &variable : config.environment)
      environment.set(variable.first, plist::makeString(variable.second));

    entry.set("EnvironmentVariables", environment);

    if (hosted)
      boolean("IsAppHostedTestBundle", true);

    boolean("IsMemoryTaggingAddressSanitizerEnabled", false);

    if (!testable.selectedTests.empty())
      entry.set("OnlyTestIdentifiers", makeStrings(testable.selectedTests));

    string("PreferredScreenCaptureFormat", "screenRecording");
    entry.set("ProcessNamesForCrashReportCollection",
              makeStrings(processes));
    string("ProductModuleName", table.get("PRODUCT_MODULE_NAME"));

    if (!testable.skippedTests.empty())
      entry.set("SkipTestIdentifiers", makeStrings(testable.skippedTests));

    string("SystemAttachmentLifetime", "deleteOnSuccess");

    if (hosted && util::startsWith(bundle, host + "/"))
      string("TestBundlePath", "__TESTHOST__" + bundle.substr(host.size()));
    else
      string("TestBundlePath", relative(bundle));

    if (hosted) {
      for (const exec::Target &other : targets) {
        if (getProductPath(other) == host)
          string("TestHostBundleIdentifier",
                 other.table.get("PRODUCT_BUNDLE_IDENTIFIER"));
      }

      string("TestHostPath", relative(host));
    } else {
      string("TestHostPath", "__PLATFORMS__/MacOSX.platform/Developer/"
                             "Library/Xcode/Agents/xctest");
    }

    if (!plan.fromFile)
      string("TestInteropMode", "complete");

    string("TestLanguage", "");
    string("TestRegion", "");
    boolean("TestTimeoutsEnabled", config.timeoutsEnabled);
    entry.set("TestingEnvironmentVariables",
              describeTestingEnvironment(plan, hosted));
    entry.set("ToolchainsSettingValue", plist::makeArray());
    string("UserAttachmentLifetime", "deleteOnSuccess");
    return entry;
  }

  plist::Value describeTestingEnvironment(const TestPlan &plan,
                                          bool hosted) const {
    std::string dirs;

    for (const std::string &dir : builtDirs)
      dirs += (dirs.empty() ? "" : ":") + dir;

    plist::Value environment = plist::makeDict();
    auto set = [&environment](const char *key, const std::string &value) {
      environment.set(key, plist::makeString(value));
    };

    set("DYLD_FRAMEWORK_PATH",
        dirs + ":__SHAREDFRAMEWORKS__:__PLATFORMS__/MacOSX.platform/"
               "Developer/Library/Frameworks");
    set("DYLD_INSERT_LIBRARIES",
        std::string(hosted ? "__TESTHOST__/Contents/Frameworks/"
                             "libXCTestBundleInject.dylib:"
                           : "") +
            "__DEVELOPERUSRLIB__/libMainThreadChecker.dylib:"
            "/usr/lib/libRPAC.dylib");
    set("DYLD_LIBRARY_PATH",
        dirs + ":__PLATFORMS__/MacOSX.platform/Developer/usr/lib");
    set("PERFC_SUPPRESS_SYSTEM_REPORTS", "1");

    if (hosted)
      set("XCInjectBundleInto", "unused");

    set("XCODE_SCHEME_NAME", selection.scheme->name);

    if (!plan.name.empty())
      set("XCODE_TEST_PLAN_NAME", plan.name);

    set("__XCODE_BUILT_PRODUCTS_DIR_PATHS", dirs);
    set("__XPC_DYLD_FRAMEWORK_PATH", dirs);
    set("__XPC_DYLD_LIBRARY_PATH", dirs);
    return environment;
  }

  const Selection &selection;
  const std::vector<exec::Target> &targets;
  std::string root; // where the file is, what __TESTROOT__ stands for
  std::set<std::string> bundleIDs;
  std::set<std::string> products;
  std::set<std::string> builtDirs;
  std::set<std::string> processes;
};

} // unnamed namespace

bool writeXCTestRunFiles(const Selection &selection,
                         const std::vector<exec::Target> &targets,
                         std::vector<std::string> &warnings,
                         std::string &error) {
  if (selection.scheme->testCoverage)
    warnings.push_back("warning: the .xctestrun file has no code coverage "
                       "information");

  for (const TestPlan &plan : selection.testPlans) {
    if (!Writer(selection, targets).write(plan, warnings, error))
      return false;
  }

  return true;
}

} // namespace program
