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


// The steps for Swift sources (src/plan/swift.h). The names of the files and
// the arguments are those of the build logs and directories of Xcode 27.3.

#include <algorithm>
#include <string>
#include <vector>

#include "common/base/json/json.h"
#include "harness/toolchain.h"
#include "plan/swift.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<std::pair<std::string, std::string>> Settings;

settings::Table makeTable(const Settings &settings = {}) {
  settings::Table table;
  table.push("SRCROOT", "/src");
  table.push("SDKROOT", "/sdk");
  table.push("TARGET_NAME", "the target");
  table.push("PRODUCT_NAME", "product");
  table.push("PRODUCT_MODULE_NAME", "Module");
  table.push("SWIFT_VERSION", "5.0");
  table.push("SWIFT_PLATFORM_TARGET_PREFIX", "macos");
  table.push("LLVM_TARGET_TRIPLE_OS_VERSION", "macos13.0");
  table.push("DERIVED_FILE_DIR", "/tmp/DerivedSources");
  table.push("PER_ARCH_OBJECT_FILE_DIR", "/obj");
  table.push("BUILT_PRODUCTS_DIR", "/products");
  table.push("TARGET_BUILD_DIR", "/dst");
  table.push("MODULES_FOLDER_PATH", "F.framework/Versions/A/Modules");
  table.push("PUBLIC_HEADERS_FOLDER_PATH", "F.framework/Versions/A/Headers");

  for (const auto &setting : settings)
    table.push(setting.first, setting.second);

  return table;
}

// The steps for a.swift and "b c.swift". They start xcrun to ask for the
// version of the compiler.
std::vector<plan::Step> planCompile(const Settings &settings,
                                    const std::string &bridgingHeader = "") {
  ut::ScopedEnv path("PATH", (harness::makeFakeToolchain() + ":/usr/bin:/bin")
                                 .c_str());
  plan::SwiftInputs inputs;
  inputs.arch = "arm64";
  inputs.triple = "arm64-apple-macos13.0";
  inputs.sources = {{"/src/a.swift", "/obj/a.o"},
                    {"/src/b c.swift", "/obj/b c.o"}};
  inputs.headerArguments = {"-I/hmap"};
  inputs.moduleDirs = {"/other/products"};
  inputs.bridgingHeader = bridgingHeader;
  inputs.jobs = 3;
  plan::Step verification;
  return plan::planSwiftCompile(makeTable(settings), inputs, verification);
}

std::string join(const std::vector<std::string> &items) {
  std::string text;

  for (const std::string &item : items)
    text += (text.empty() ? "" : " ") + item;

  return text;
}

} // unnamed namespace

TEST("the steps of an incremental Swift compile") {
  const std::vector<plan::Step> steps = planCompile({});
  REQUIRE(steps.size() == 3);
  CHECK_EQ(steps[0].outputs[0], "/obj/product.SwiftFileList");
  CHECK_EQ(steps[0].content, "/src/a.swift\n/src/b\\ c.swift\n");
  CHECK_EQ(steps[1].outputs[0], "/obj/the target-OutputFileMap.json");

  const plan::Step &compile = steps[2];
  CHECK_EQ(compile.kind + " " + compile.title,
           "SwiftDriver\\ Compilation the\\ target normal arm64 "
           "com.apple.xcode.tools.swift.compiler");
  const std::string command = " " + join(compile.command) + " ";

  for (const char *part :
       {" -module-name Module ", " @/obj/product.SwiftFileList ",
        " -sdk /sdk -target arm64-apple-macos13.0 ",
        " -I /products ", " -I /other/products -F /other/products ",
        " -c -j3 -enable-batch-mode -incremental "
        "-output-file-map /obj/the target-OutputFileMap.json ",
        " -emit-module -emit-module-path /obj/Module.swiftmodule ",
        " -Xcc -I/hmap ",
        " -emit-objc-header -emit-objc-header-path /obj/Module-Swift.h ",
        " -working-directory /src ",
        " -experimental-emit-module-separately -disable-cmo "})
    CHECK_CONTAINS(command, part);

  CHECK_NOT_CONTAINS(command, "-num-threads");
  CHECK_EQ(join(compile.outputs),
           "/obj/a.o /obj/b c.o /obj/Module.swiftmodule /obj/Module.swiftdoc "
           "/obj/Module.swiftsourceinfo /obj/Module.abi.json "
           "/obj/Module-Swift.h");
  CHECK_EQ(compile.dependencyFile, "/obj/the target-primary-emit-module.d");
  CHECK_EQ(join(compile.incrementalState), "/obj/the target-primary.priors");
  CHECK(compile.checksOutputs);

  // Both keys for the dependencies of the module: the driver writes one or
  // the other.
  json::Value map;
  REQUIRE(json::parse(steps[1].content, map));
  CHECK_EQ(map[""]["dependencies"].string, "/obj/the target-primary.d");
  CHECK_EQ(map[""]["emit-module-dependencies"].string,
           "/obj/the target-primary-emit-module.d");
  CHECK_EQ(map[""]["swift-dependencies"].string,
           "/obj/the target-primary.swiftdeps");
  CHECK_EQ(map["/src/b c.swift"]["object"].string, "/obj/b c.o");
  CHECK_EQ(map["/src/b c.swift"]["swift-dependencies"].string,
           "/obj/b c.swiftdeps");
}

TEST("the steps of a whole module Swift compile") {
  const std::vector<plan::Step> steps =
      planCompile({{"SWIFT_COMPILATION_MODE", "wholemodule"}});
  REQUIRE(steps.size() == 3);
  const std::string command = " " + join(steps[2].command) + " ";
  CHECK_CONTAINS(command, " -c -num-threads 3 -output-file-map ");
  CHECK_CONTAINS(command, " -no-emit-module-separately-wmo ");
  CHECK_NOT_CONTAINS(command, " -incremental ");
  CHECK_NOT_CONTAINS(command, " -enable-batch-mode ");
  CHECK_EQ(steps[2].dependencyFile, "/obj/the target-primary.d");
  CHECK(steps[2].incrementalState.empty());
}

TEST("settings that turn parts of the Swift driver off") {
  std::vector<plan::Step> steps =
      planCompile({{"SWIFT_ENABLE_BATCH_MODE", "NO"},
                   {"SWIFT_ENABLE_INCREMENTAL_COMPILATION", "NO"},
                   {"SWIFT_OBJC_INTERFACE_HEADER_NAME", ""}});
  const std::string command = " " + join(steps[2].command) + " ";
  CHECK_NOT_CONTAINS(command, " -incremental ");
  CHECK_NOT_CONTAINS(command, " -enable-batch-mode ");
  CHECK_NOT_CONTAINS(command, "-emit-objc-header");
  CHECK(steps[2].incrementalState.empty());
}

TEST("the bridging header of a Swift compile") {
  plan::Step step = planCompile({}, "/src/b.h").back();
  std::string command = " " + join(step.command) + " ";
  CHECK_CONTAINS(command, " -import-objc-header /src/b.h -working-directory ");
  CHECK_NOT_CONTAINS(command, "-disable-bridging-pch");
  CHECK_CONTAINS(join(step.inputs), "/src/b.h");

  step = planCompile({{"SWIFT_PRECOMPILE_BRIDGING_HEADER", "NO"}}, "/src/b.h")
             .back();
  CHECK_CONTAINS(join(step.command), "swiftc -disable-bridging-pch ");
}

TEST("where the Swift header and module go") {
  static const struct {
    const char *name;
    Settings settings;
    const char *header;
    const char *module;
  } Rows[] = {
      {"tool", {}, "/tmp/DerivedSources/Module-Swift.h",
       "/products/Module.swiftmodule"},
      {"framework",
       {{"WRAPPER_EXTENSION", "framework"}},
       "/dst/F.framework/Versions/A/Headers/Module-Swift.h",
       "/dst/F.framework/Versions/A/Modules/Module.swiftmodule"},
      {"framework that keeps its header",
       {{"WRAPPER_EXTENSION", "framework"},
        {"SWIFT_INSTALL_OBJC_HEADER", "NO"}},
       "/tmp/DerivedSources/Module-Swift.h",
       "/dst/F.framework/Versions/A/Modules/Module.swiftmodule"},
      {"directory for the header",
       {{"SWIFT_OBJC_INTERFACE_HEADER_DIR", "/headers"}},
       "/headers/Module-Swift.h",
       "/products/Module.swiftmodule"},
      {"framework with a directory for the header",
       {{"WRAPPER_EXTENSION", "framework"},
        {"SWIFT_OBJC_INTERFACE_HEADER_DIR", "/headers"}},
       "/dst/F.framework/Versions/A/Headers/Module-Swift.h",
       "/dst/F.framework/Versions/A/Modules/Module.swiftmodule"},
      {"other names",
       {{"SWIFT_MODULE_NAME", "M"},
        {"SWIFT_OBJC_INTERFACE_HEADER_NAME", "H.h"}},
       "/tmp/DerivedSources/H.h",
       "/products/M.swiftmodule"},
      {"no module", {{"SWIFT_INSTALL_MODULE", "NO"}}, "", ""},
      {"no header",
       {{"SWIFT_OBJC_INTERFACE_HEADER_NAME", ""}},
       "",
       "/products/Module.swiftmodule"},
  };

  for (const auto &row : Rows) {
    ut::Context context(row.name);
    const settings::Table table = makeTable(row.settings);
    CHECK_EQ(plan::getSwiftHeaderPath(table), row.header);
    CHECK_EQ(plan::getSwiftModuleDir(table), row.module);
  }
}

TEST("the files of an installed Swift module") {
  ut::ScopedEnv path("PATH", (harness::makeFakeToolchain() + ":/usr/bin:/bin")
                                 .c_str());
  const auto getNames = [](const Settings &settings) {
    std::string names;

    for (const plan::SwiftModuleFile &file : plan::getSwiftModuleFiles(
             makeTable(settings), {"arm64"}, "/M.swiftmodule"))
      names += file.source + " " + file.destination + "\n";

    return names;
  };

  CHECK_EQ(getNames({}),
           "/obj/Module.swiftmodule "
           "/M.swiftmodule/arm64-apple-macos.swiftmodule\n"
           "/obj/Module.swiftdoc /M.swiftmodule/arm64-apple-macos.swiftdoc\n"
           "/obj/Module.abi.json /M.swiftmodule/arm64-apple-macos.abi.json\n"
           "/obj/Module.swiftsourceinfo "
           "/M.swiftmodule/Project/arm64-apple-macos.swiftsourceinfo\n");
  CHECK_NOT_CONTAINS(getNames({{"DEPLOYMENT_POSTPROCESSING", "YES"}}),
                     "swiftsourceinfo");
  CHECK_NOT_CONTAINS(getNames({{"SWIFT_INSTALL_MODULE_ABI_DESCRIPTOR", "NO"}}),
                     "abi.json");
}
