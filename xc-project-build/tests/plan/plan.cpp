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


// The steps that build a target (src/plan/plan.h). The kinds and titles of
// the steps and the order of the arguments that both sides have follow
// the build log of Apple's xcodebuild 26.6 for the same projects.

#include <map>
#include <string>
#include <vector>

#include "build/settings.h"
#include "common/base/util/bytes.h"
#include "harness/program.h"
#include "harness/sdk.h"
#include "plan/plan.h"
#include "plan/swift.h"
#include "test-framework/files.h"
#include "test-framework/test.h"
#include "common/crypto/md5.h"
#include "common/base/util/text.h"

namespace {

struct Planned {
  project::Project project;
  build::TargetSettings settings;
  std::vector<plan::Step> steps;
};

void makePlan(const std::string &name, const std::string &targetName,
              const std::vector<std::pair<std::string, std::string>> &overrides,
              Planned &planned,
              const std::string &configuration = "Debug") {
  ut::ScopedEnv path("PATH", (harness::makeFakeSDKs() + ":/usr/bin:/bin")
                                 .c_str());
  std::string error;
  std::string file = name + ".xcodeproj";

  if (name == "model")
    file = "Model.xcodeproj";

  REQUIRE(project::readProject(harness::projectDir(name) + "/" + file,
                               planned.project, error));
  const project::Target *target = planned.project.findTarget(targetName);
  REQUIRE(target);

  build::Request request;
  request.configuration = configuration;
  request.overrides = overrides;
  request.user = "tester";
  request.home = "/home/tester";
  request.nativeArch = "x86_64";
  REQUIRE(build::makeSettings(planned.project, *target, request,
                              planned.settings, error));

  std::map<std::string, graph::TargetProduct> products;

  for (const project::Target *each : planned.project.getTargets()) {
    products[each->id].productName = each->name;
    products[each->id].framework = false;
    build::TargetSettings settings;
    REQUIRE(build::makeSettings(planned.project, *each, request, settings,
                                error));
    products[each->id].definesModule =
        settings.table.get("DEFINES_MODULE") == "YES";
    products[each->id].reference = each->productReference;
    products[each->id].productPath = settings.table.get("TARGET_BUILD_DIR") +
                                     "/" +
                                     settings.table.get("FULL_PRODUCT_NAME");
    products[each->id].productHeaders = plan::getProductHeaders(
        planned.project, *each, settings.table);
  }

  // As a build of all targets.
  plan::BuildContext context;

  for (const auto &product : products)
    context.moduleInBuild |= product.second.definesModule;

  planned.steps =
      plan::planTarget(planned.project, *target, planned.settings.table,
                       products, nullptr, context);
}

// The arguments of a C compile step in front of -isysroot and behind it,
// as in the build log of Apple's xcodebuild 26.6 for a C file of a project
// with modules.
const char *const CWarnings =
    "-fmessage-length=0 -fdiagnostics-show-note-include-stack "
    "-fmacro-backtrace-limit=0 -fno-color-diagnostics "
    "-Wnon-modular-include-in-framework-module "
    "-Werror=non-modular-include-in-framework-module -Wno-trigraphs "
    "-Wno-missing-field-initializers -Wno-missing-prototypes "
    "-Wno-return-type -Wno-missing-braces -Wparentheses -Wswitch "
    "-Wno-unused-function -Wno-unused-label -Wno-unused-parameter "
    "-Wno-unused-variable -Wunused-value -Wno-empty-body "
    "-Wno-uninitialized -Wno-unknown-pragmas -Wno-shadow "
    "-Wno-four-char-constants -Wno-conversion -Wno-constant-conversion "
    "-Wno-int-conversion -Wno-bool-conversion -Wno-enum-conversion "
    "-Wno-float-conversion -Wno-non-literal-null-conversion "
    "-Wno-objc-literal-conversion -Wshorten-64-to-32 -Wpointer-sign "
    "-Wno-newline-eof -Wno-implicit-fallthrough";

const char *const CWarningsAfterSysroot =
    "-fstrict-aliasing -Wdeprecated-declarations -Wno-sign-conversion "
    "-Wno-infinite-recursion -Wno-comma -Wno-block-capture-autoreleasing "
    "-Wno-strict-prototypes -Wno-semicolon-before-method-body";

std::string kinds(const std::vector<plan::Step> &steps) {
  std::string text;

  for (const plan::Step &step : steps)
    text += (text.empty() ? "" : ",") + step.kind;

  return text;
}

std::string join(const std::vector<std::string> &items) {
  std::string text;

  for (const std::string &item : items)
    text += (text.empty() ? "" : " ") + item;

  return text;
}

const plan::Step *findStep(const std::vector<plan::Step> &steps,
                           const std::string &kind,
                           const std::string &titlePart = std::string()) {
  for (const plan::Step &step : steps) {
    if (step.kind == kind && step.title.find(titlePart) != std::string::npos)
      return &step;
  }

  return nullptr;
}

} // unnamed namespace

TEST("a universal static library") {
  Planned p;
  makePlan("static-lib", "mylib", {}, p);
  const std::string dir = harness::projectDir("static-lib");
  const std::string temp = dir + "/build/static-lib.build/Debug/mylib.build";

  // The overlay of the product headers comes first; it is the same for
  // all targets of the project. As in Apple's all-product-headers.yaml of
  // static-lib, the public header is in a folder named after the last
  // part of PUBLIC_HEADERS_FOLDER_PATH (include/mylib).
  REQUIRE(!p.steps.empty());
  CHECK_EQ(p.steps[0].kind, "WriteAuxiliaryFile");
  CHECK(p.steps[0].global);
  CHECK_EQ(p.steps[0].content,
           "{\"case-sensitive\":\"false\",\"roots\":[{\"contents\":[{"
           "\"external-contents\":\"" +
               dir + "/mylib.h\",\"name\":\"mylib.h\",\"type\":\"file\"}],"
                     "\"name\":\"" +
               dir + "/build/Debug/mylib\",\"type\":\"directory\"}],"
                     "\"version\":0}");
  p.steps.erase(p.steps.begin());

  CHECK_EQ(kinds(p.steps),
           "WriteAuxiliaryFile,WriteAuxiliaryFile,WriteAuxiliaryFile,"
           "WriteAuxiliaryFile,WriteAuxiliaryFile,WriteAuxiliaryFile,"
           "MkDir,CpHeader,CompileC,CompileC,CompileC,CompileC,"
           "CreateBuildDirectory,"
           "WriteAuxiliaryFile,Libtool,WriteAuxiliaryFile,Libtool,"
           "CreateUniversalBinary");

  CHECK_EQ(p.steps[0].title, temp + "/mylib-own-target-headers.hmap");
  CHECK_EQ(p.steps[7].title, dir + "/build/Debug/include/mylib/mylib.h " +
                                 dir + "/mylib.h");
  CHECK_EQ(p.steps[8].title,
           temp + "/Objects-normal/arm64/mylib.o " + dir +
               "/mylib.c normal arm64 c "
               "com.apple.compilers.llvm.clang.1_0.compiler");
  CHECK_EQ(join(p.steps[8].command),
           "xcrun clang -x c -target arm64-apple-macos11.0 " +
               std::string(CWarnings) + " -isysroot " +
               harness::fakeSDKPath("macosx") + " " + CWarningsAfterSysroot +
               " -std=gnu11 -fmodules -fpascal-strings -O0 -DDEBUG=1 -g "
               "-iquote " +
               temp +
               "/mylib-generated-files.hmap -I" + temp +
               "/mylib-own-target-headers.hmap -I" + temp +
               "/mylib-all-target-headers.hmap -iquote " + temp +
               "/mylib-project-headers.hmap -I" + dir +
               "/build/Debug/include -I" + temp +
               "/DerivedSources-normal/arm64 -I" + temp +
               "/DerivedSources/arm64 -I" + temp + "/DerivedSources -F" +
               dir + "/build/Debug -MMD -MT dependencies -MF " + temp +
               "/Objects-normal/arm64/mylib.d --serialize-diagnostics " +
               temp + "/Objects-normal/arm64/mylib.dia -c " + dir +
               "/mylib.c -o " + temp + "/Objects-normal/arm64/mylib.o");

  CHECK_EQ(p.steps[13].content, temp + "/Objects-normal/arm64/mylib.o\n" +
                                    temp + "/Objects-normal/arm64/other.o\n");
  CHECK_EQ(p.steps[14].title, temp + "/Objects-normal/arm64/Binary/"
                                     "libmylib.a normal arm64");
  CHECK_EQ(join(p.steps[14].command),
           "xcrun libtool -static -arch_only arm64 -D -syslibroot " +
               harness::fakeSDKPath("macosx") + " -L" + dir +
               "/build/Debug -filelist " + temp +
               "/Objects-normal/arm64/mylib.LinkFileList -dependency_info " +
               temp +
               "/Objects-normal/arm64/mylib_libtool_dependency_info.dat -o " +
               temp + "/Objects-normal/arm64/Binary/libmylib.a");
  CHECK_EQ(p.steps[17].title,
           dir + "/build/Debug/libmylib.a normal arm64\\ x86_64");
  CHECK_EQ(join(p.steps[17].command),
           "xcrun lipo -create " + temp +
               "/Objects-normal/arm64/Binary/libmylib.a " + temp +
               "/Objects-normal/x86_64/Binary/libmylib.a -output " + dir +
               "/build/Debug/libmylib.a");
}

TEST("a tool for one architecture is linked in place and signed") {
  Planned p;
  makePlan("tool", "tool", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("tool");
  const std::string temp = dir + "/build/tool.build/Debug/tool.build";

  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_EQ(link->title, dir + "/build/Debug/tool normal");
  CHECK_EQ(join(link->command),
           "xcrun clang -Xlinker -reproducible -target "
           "x86_64-apple-macos11.0 -isysroot " +
               harness::fakeSDKPath("macosx") +
               " -O0 -Xlinker -no_warn_duplicate_libraries -L" + dir +
               "/build/Debug -F" + dir + "/build/Debug -filelist " + temp +
               "/Objects-normal/x86_64/tool.LinkFileList -Xlinker "
               "-object_path_lto -Xlinker " +
               temp + "/Objects-normal/x86_64/tool_lto.o -Xlinker "
                      "-no_deduplicate -Xlinker -dependency_info -Xlinker " +
               temp + "/Objects-normal/x86_64/tool_dependency_info.dat "
                      "-Xlinker -no_adhoc_codesign -o " +
               dir + "/build/Debug/tool");
  CHECK(!findStep(p.steps, "CreateUniversalBinary"));

  const plan::Step *sign = findStep(p.steps, "CodeSign");
  REQUIRE(sign);
  CHECK_EQ(join(sign->command),
           "codesign --force --sign - --entitlements " + temp +
               "/tool.xcent --timestamp=none --generate-entitlement-der "
               "--strip-disallowed-xattrs " +
               dir + "/build/Debug/tool");
  CHECK(sign->barrier);
  CHECK(sign->afterChanges);
  CHECK_EQ(p.steps.back().kind, "CodeSign");
}

// The entitlements of the log of the tool project: an empty application
// identifier and get-task-allow.
TEST("the entitlements of a tool") {
  Planned p;
  makePlan("tool", "tool", {{"ARCHS", "x86_64"}}, p);
  const std::string temp =
      harness::projectDir("tool") + "/build/tool.build/Debug/tool.build";
  const std::string expected =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
      "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
      "<plist version=\"1.0\">\n<dict>\n"
      "\t<key>com.apple.application-identifier</key>\n"
      "\t<string></string>\n"
      "\t<key>com.apple.security.get-task-allow</key>\n"
      "\t<true/>\n</dict>\n</plist>\n";

  const plan::Step *derived =
      findStep(p.steps, "WriteAuxiliaryFile", "/Entitlements.plist");
  REQUIRE(derived);
  CHECK_EQ(derived->title, temp + "/DerivedSources/Entitlements.plist");
  CHECK_EQ(derived->content, expected);

  const plan::Step *packaging = findStep(p.steps, "ProcessProductPackaging");
  REQUIRE(packaging);
  CHECK_EQ(packaging->title, "\"\" " + temp + "/tool.xcent");
  CHECK_EQ(join(packaging->command),
           "builtin-productPackagingUtility -entitlements -format xml -o " +
               temp + "/tool.xcent");
  CHECK_EQ(packaging->content, expected);
  CHECK_EQ(join(packaging->outputs), temp + "/tool.xcent");

  // With a bundle identifier, as for GenTool of genplist.
  makePlan("genplist", "GenTool", {{"ARCHS", "x86_64"}}, p);
  derived = findStep(p.steps, "WriteAuxiliaryFile", "/Entitlements.plist");
  REQUIRE(derived);
  CHECK_CONTAINS(derived->content,
                 "\t<key>com.apple.application-identifier</key>\n"
                 "\t<string>org.example.GenTool</string>\n");
}

// Measured: a dynamic library gets the application identifier only, an
// app with an entitlements file the entries of the file and
// get-task-allow, a framework none.
TEST("the entitlements of libraries, apps and frameworks") {
  Planned dylib;
  makePlan("dylib", "dyn", {{"ARCHS", "x86_64"}}, dylib);
  const plan::Step *step = findStep(dylib.steps, "ProcessProductPackaging");
  REQUIRE(step);
  CHECK_CONTAINS(step->content, "<key>com.apple.application-identifier");
  CHECK_NOT_CONTAINS(step->content, "get-task-allow");

  Planned app;
  makePlan("app", "app", {{"ARCHS", "x86_64"}}, app);
  const std::string dir = harness::projectDir("app");
  step = findStep(app.steps, "ProcessProductPackaging");
  REQUIRE(step);
  CHECK_EQ(step->title, dir + "/app.entitlements " + dir +
                            "/build/app.build/Debug/app.build/app.app.xcent");
  CHECK_CONTAINS(join(step->command), "builtin-productPackagingUtility " +
                                          dir + "/app.entitlements "
                                                "-entitlements -format xml");
  CHECK_EQ(join(step->inputs), dir + "/app.entitlements");
  CHECK_CONTAINS(step->content, "\t<key>com.apple.security.app-sandbox"
                                "</key>\n\t<false/>\n\t<key>com.apple."
                                "security.get-task-allow</key>\n\t<true/>");
  CHECK_NOT_CONTAINS(step->content, "application-identifier");

  Planned framework;
  makePlan("framework", "MyFW", {{"ARCHS", "x86_64"}}, framework);
  CHECK(!findStep(framework.steps, "ProcessProductPackaging"));
  const plan::Step *sign = findStep(framework.steps, "CodeSign");
  REQUIRE(sign);
  CHECK_NOT_CONTAINS(join(sign->command), "--entitlements");
}

// Xcode 27.3 adds the entitlement of the product type to an App Clip, also
// without CODE_SIGN_INJECT_BASE_ENTITLEMENTS.
TEST("the entitlements of an App Clip") {
  for (const char *inject : {"YES", "NO"}) {
    Planned clip;
    makePlan("app-clip", "Clip",
             {{"SDKROOT", "iphoneos"},
              {"CODE_SIGN_INJECT_BASE_ENTITLEMENTS", inject}},
             clip);
    const plan::Step *step = findStep(clip.steps, "ProcessProductPackaging");
    REQUIRE(step);
    CHECK_CONTAINS(step->content,
                   "<key>com.apple.developer.on-demand-install-capable</key>"
                   "\n\t<true/>");
    CHECK_CONTAINS(step->content,
                   "<key>com.apple.developer.parent-application-identifiers"
                   "</key>");
  }
}

TEST("inputs and outputs of the steps") {
  Planned p;
  makePlan("tool", "tool", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("tool");
  const std::string temp = dir + "/build/tool.build/Debug/tool.build";
  const std::string objects = temp + "/Objects-normal/x86_64";

  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_EQ(join(compile->outputs), objects + "/main.o");
  CHECK_EQ(compile->dependencyFile, objects + "/main.d");
  REQUIRE(!compile->inputs.empty());
  CHECK_EQ(compile->inputs[0], dir + "/main.c");
  // The header maps of the target.
  CHECK_CONTAINS(join(compile->inputs), temp + "/tool-project-headers.hmap");
  CHECK(!compile->barrier);

  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_EQ(join(link->inputs),
           objects + "/tool.LinkFileList " + objects + "/main.o");
  CHECK_EQ(join(link->outputs), dir + "/build/Debug/tool");

  const plan::Step *list =
      findStep(p.steps, "WriteAuxiliaryFile", "tool.LinkFileList");
  REQUIRE(list);
  CHECK_EQ(join(list->outputs), list->title);

  const plan::Step *create = findStep(p.steps, "CreateBuildDirectory");
  REQUIRE(create);
  CHECK_EQ(join(create->outputs), dir + "/build/Debug");
}

TEST("a framework without version settings gets no version options") {
  // The Ld line of the Core framework of the multi-target project, whose
  // DYLIB_COMPATIBILITY_VERSION and DYLIB_CURRENT_VERSION are not set, has
  // neither -compatibility_version nor -current_version.
  Planned p;
  makePlan("multi-target", "Core", {{"ARCHS", "x86_64"}}, p);
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  const std::string command = join(link->command);
  CHECK_CONTAINS(command, " -dynamiclib ");
  CHECK(command.find("-compatibility_version") == std::string::npos);
  CHECK(command.find("-current_version") == std::string::npos);

  // A dynamic library without them has version 1, as lo-dyn of link-opts.
  makePlan("link-opts", "lo-dyn", {{"ARCHS", "x86_64"}}, p);
  link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_CONTAINS(join(link->command),
                 " -Xlinker -no_adhoc_codesign -compatibility_version 1 "
                 "-current_version 1 -o ");
}

TEST("the directory of the products is created for the whole build") {
  Planned p;
  makePlan("tool", "tool", {{"ARCHS", "x86_64"}}, p);
  const plan::Step *create = findStep(p.steps, "CreateBuildDirectory");
  REQUIRE(create);
  CHECK(create->global);
  CHECK_EQ(create->title, harness::projectDir("tool") + "/build/Debug");
  CHECK_EQ(join(create->command),
           "builtin-create-build-directory " + create->title);
  CHECK_EQ(create->dir, harness::projectDir("tool") + "/tool.xcodeproj");
  CHECK(!findStep(p.steps, "MkDir"));
  CHECK_EQ(plan::formatStep(*create, "tool", "tool"),
           "CreateBuildDirectory " + create->title + "\n    cd " +
               create->dir + "\n    builtin-create-build-directory " +
               create->title + "\n\n");
}

TEST("a device target is linked without -no_adhoc_codesign") {
  Planned p;
  makePlan("tool", "tool", {{"SDKROOT", "iphoneos"}, {"ARCHS", "arm64"}}, p);
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  const std::string command = join(link->command);
  CHECK_CONTAINS(command, " -Xlinker -dead_strip -Xlinker -object_path_lto ");
  CHECK_NOT_CONTAINS(command, "-no_adhoc_codesign");
}

TEST("a framework is linked as a dynamic library") {
  Planned p;
  makePlan("framework", "MyFW", {{"ARCHS", "arm64"}}, p);
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  const std::string command = join(link->command);
  CHECK_CONTAINS(command, " -target arm64-apple-macos11.0 -dynamiclib ");
  CHECK_CONTAINS(command, " -install_name @rpath/MyFW.framework/Versions/A/"
                          "MyFW ");
  CHECK_CONTAINS(command, " -fobjc-link-runtime ");
  CHECK_CONTAINS(command, " -framework Foundation ");
  CHECK_CONTAINS(command, " -compatibility_version 1 -current_version 1 ");
  CHECK_CONTAINS(link->title, "/MyFW.framework/Versions/A/MyFW normal");

  const plan::Step *header = findStep(p.steps, "CpHeader", "MyFW.h ");
  REQUIRE(header);
  CHECK_CONTAINS(header->title,
                 "/build/Debug/MyFW.framework/Versions/A/Headers/MyFW.h ");
  CHECK(findStep(p.steps, "CpHeader", "/PrivateHeaders/MyPrivate.h "));

  const plan::Step *sign = findStep(p.steps, "CodeSign");
  REQUIRE(sign);
  CHECK_CONTAINS(sign->title, "/MyFW.framework/Versions/A");
}

// The steps of the framework project as Apple's log has them (the log of
// the framework project of the oracle, Xcode 26.6).
TEST("the layout, links and files of a framework") {
  Planned p;
  makePlan("framework", "MyFW", {{"ARCHS", "arm64"}}, p);
  const std::string dir = harness::projectDir("framework");
  const std::string temp = dir + "/build/framework.build/Debug/MyFW.build";
  const std::string wrapper = dir + "/build/Debug/MyFW.framework";
  const std::string copy =
      "builtin-copy -exclude .DS_Store -exclude CVS -exclude .svn "
      "-exclude .git -exclude .hg -strip-unsigned-binaries "
      "-strip-deterministic -strip-tool strip -resolve-src-symlinks ";

  std::string dirs;

  for (const plan::Step &step : p.steps) {
    if (step.kind == "MkDir")
      dirs += step.title.substr(dir.size() + 13) + ",";
  }

  CHECK_EQ(dirs, "MyFW.framework,MyFW.framework/Versions,"
                 "MyFW.framework/Versions/A,"
                 "MyFW.framework/Versions/A/Headers,"
                 "MyFW.framework/Versions/A/PrivateHeaders,"
                 "MyFW.framework/Versions/A/Resources,");

  const plan::Step *moduleMap =
      findStep(p.steps, "WriteAuxiliaryFile", "module.modulemap");
  REQUIRE(moduleMap);
  CHECK_EQ(moduleMap->title, temp + "/module.modulemap");
  CHECK_EQ(moduleMap->content, "framework module MyFW {\n"
                               "  umbrella header \"MyFW.h\"\n"
                               "  export *\n\n"
                               "  module * { export * }\n}\n");
  const plan::Step *copyMap = findStep(p.steps, "Copy");
  REQUIRE(copyMap);
  CHECK_EQ(copyMap->title,
           wrapper + "/Versions/A/Modules/module.modulemap " + temp +
               "/module.modulemap");
  CHECK_EQ(join(copyMap->command),
           copy + temp + "/module.modulemap " + wrapper +
               "/Versions/A/Modules");

  const plan::Step *info = findStep(p.steps, "ProcessInfoPlistFile");
  REQUIRE(info);
  CHECK_EQ(info->title, wrapper + "/Versions/A/Resources/Info.plist " + dir +
                            "/Info.plist");
  CHECK_EQ(join(info->command),
           "builtin-infoPlistUtility " + dir +
               "/Info.plist -producttype com.apple.product-type.framework "
               "-expandbuildsettings -platform macosx -o " + wrapper +
               "/Versions/A/Resources/Info.plist");

  const plan::Step *resource = findStep(p.steps, "CpResource");
  REQUIRE(resource);
  CHECK_EQ(resource->title,
           wrapper + "/Versions/A/Resources/readme.txt " + dir +
               "/readme.txt");
  CHECK_EQ(join(resource->command),
           copy + dir + "/readme.txt " + wrapper + "/Versions/A/Resources");

  std::string links;

  for (const plan::Step &step : p.steps) {
    if (step.kind == "SymLink")
      links += join(step.command) + "\n";
  }

  CHECK_EQ(links,
           "/bin/ln -sfh A " + wrapper + "/Versions/Current\n"
           "/bin/ln -sfh Versions/Current/Headers " + wrapper + "/Headers\n"
           "/bin/ln -sfh Versions/Current/PrivateHeaders " + wrapper +
               "/PrivateHeaders\n"
           "/bin/ln -sfh Versions/Current/Modules " + wrapper +
               "/Modules\n"
           "/bin/ln -sfh Versions/Current/Resources " + wrapper +
               "/Resources\n"
           "/bin/ln -sfh Versions/Current/MyFW " + wrapper + "/MyFW\n");
  const plan::Step *touch = findStep(p.steps, "Touch");
  REQUIRE(touch);
  CHECK_EQ(join(touch->command), "/usr/bin/touch -c " + wrapper);
  CHECK_EQ(p.steps.back().kind, "Touch");
  // Apple's later builds of header-maps and multi-target link and sign a
  // framework again, but do not touch it.
  CHECK(!touch->afterChanges);

  // The compile steps use the map without frameworks and the overlay of
  // the product headers, as in Apple's log.
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_CONTAINS(join(compile->command),
                 "-gmodules -fmodule-name=MyFW -fpascal-strings ");
  const std::string overlay =
      dir + "/build/framework.build/Debug/framework-" +
      util::toHex(util::toBytes(crypto::md5(dir + "/framework.xcodeproj"))) +
      "-VFS/all-product-headers.yaml";
  CHECK_CONTAINS(join(compile->command),
                 " -I" + temp + "/MyFW-all-non-framework-target-headers.hmap "
                                "-ivfsoverlay " + overlay + " -iquote ");
  CHECK_CONTAINS(join(compile->inputs), overlay);
}

TEST("a script without outputs runs in every build with a warning") {
  // Measured with script-noout: Xcode warns once per build, and not for a
  // phase with alwaysOutOfDate.
  Planned p;
  makePlan("names", "names (Mac)", {{"ARCHS", "x86_64"}}, p);
  const project::Target *target = p.project.findTarget("names (Mac)");
  REQUIRE(target);

  for (auto &phase : p.project.buildPhases)
    phase.second.outputPaths.clear();

  std::map<std::string, graph::TargetProduct> products;
  std::vector<plan::Step> steps =
      plan::planTarget(p.project, *target, p.settings.table, products);
  const plan::Step *run = findStep(steps, "PhaseScriptExecution");
  REQUIRE(run);
  CHECK(run->always);
  CHECK_EQ(run->warning,
           "warning: Run script build phase 'Write ran.txt' will be run "
           "during every build because it does not specify any outputs. To "
           "address this issue, either add output dependencies to the "
           "script phase, or configure it to run in every build by "
           "unchecking \"Based on dependency analysis\" in the script phase. "
           "(in target 'names (Mac)' from project 'names')");

  for (auto &phase : p.project.buildPhases)
    phase.second.alwaysOutOfDate = true;

  steps = plan::planTarget(p.project, *target, p.settings.table, products);
  run = findStep(steps, "PhaseScriptExecution");
  REQUIRE(run);
  CHECK(run->always);
  CHECK_EQ(run->warning, "");
}

TEST("paths of a script phase are relative to SRCROOT") {
  Planned p;
  makePlan("names", "names (Mac)", {{"ARCHS", "x86_64"}}, p);
  const project::Target *target = p.project.findTarget("names (Mac)");
  REQUIRE(target);
  const std::string list = ut::tmpDir() + "/in.xcfilelist";
  REQUIRE(ut::writeFile(list, "# comment\n\n$(SRCROOT)/a b.h\r\nc.h\n"));

  for (auto &phase : p.project.buildPhases) {
    phase.second.inputPaths = {"in.txt"};
    phase.second.outputPaths = {"gen/out.h"};
    phase.second.inputFileListPaths = {list};
    phase.second.dependencyFile = "$(DERIVED_FILE_DIR)/script.d";
  }

  const std::vector<plan::Step> steps =
      plan::planTarget(p.project, *target, p.settings.table, {});
  const plan::Step *run = findStep(steps, "PhaseScriptExecution");
  REQUIRE(run);
  const std::string dir = harness::projectDir("names");
  REQUIRE(run->inputs.size() == 5);
  CHECK_EQ(run->inputs[1], dir + "/in.txt");
  CHECK_EQ(run->inputs[2], list);
  CHECK_EQ(run->inputs[3], dir + "/a b.h");
  CHECK_EQ(run->inputs[4], dir + "/c.h");
  CHECK_EQ(join(run->outputs), dir + "/gen/out.h");
  CHECK_EQ(run->dependencyFile,
           p.settings.table.get("DERIVED_FILE_DIR") + "/script.d");
}

TEST("a source tree with a relative value is relative to SRCROOT") {
  Planned p;
  makePlan("names", "names (Mac)", {{"ARCHS", "x86_64"}}, p);
  const project::Target *target = p.project.findTarget("names (Mac)");
  REQUIRE(target);
  std::string source;

  for (auto &ref : p.project.fileReferences) {
    if (util::endsWith(ref.second.path, ".c")) {
      ref.second.sourceTree = "VENDOR_ROOT";
      ref.second.path = source = "x.c";
      break;
    }
  }

  REQUIRE(!source.empty());
  p.settings.table.push("VENDOR_ROOT", "vendor");
  const std::vector<plan::Step> steps =
      plan::planTarget(p.project, *target, p.settings.table, {});
  const plan::Step *compile = findStep(steps, "CompileC");
  REQUIRE(compile);
  CHECK_CONTAINS(join(compile->command),
                 harness::projectDir("names") + "/vendor/x.c");
}

// As Xcode 27.3, libtool gets -l and takes the first library of this name in
// the search paths, whatever file the Frameworks phase names.
TEST("the input of libtool is the library that it takes") {
  Planned p;
  const std::string other = ut::tmpDir() + "/other";
  makePlan("static-libs", "main",
           {{"ARCHS", "arm64"}, {"LIBRARY_SEARCH_PATHS", other}}, p, "Release");
  const project::Target *target = p.project.findTarget("main");
  REQUIRE(target);
  project::FileReference &ref =
      p.project.fileReferences["F00000000000000000000005"];
  ref.path = "vendor/libFoo.a";
  const std::string dir = harness::projectDir("static-libs");

  const auto inputs = [&]() {
    const std::vector<plan::Step> steps =
        plan::planTarget(p.project, *target, p.settings.table, {});
    const plan::Step *libtool = findStep(steps, "Libtool");
    REQUIRE(libtool);
    CHECK_CONTAINS(join(libtool->command), " -lFoo ");
    return join(libtool->inputs);
  };

  CHECK_CONTAINS(inputs(), dir + "/vendor/libFoo.a");
  REQUIRE(ut::writeFile(other + "/libFoo.a", ""));
  CHECK_CONTAINS(inputs(), other + "/libFoo.a");
  CHECK_NOT_CONTAINS(inputs(), dir + "/vendor/libFoo.a");
}

// Measured with Xcode 27.3. It keeps the CR of a CRLF line, though, and joins
// such lines.
TEST("the file lists of a script phase") {
  Planned p;
  makePlan("names", "names (Mac)", {{"ARCHS", "x86_64"}}, p);
  const project::Target *target = p.project.findTarget("names (Mac)");
  REQUIRE(target);
  const std::string in = ut::tmpDir() + "/in put.xcfilelist";
  const std::string out = ut::tmpDir() + "/out.xcfilelist";
  REQUIRE(ut::writeFile(
      in, "# comment\n\n$(SRCROOT)/in1\n  in 2  \r\n\t# comment\n"
          "${SRCROOT}/in1 # no comment\n\"quoted\"\n$(NOPE)\n$(NOPE)/x\n"
          "~/home\n//slashes\n./dot/../in1\n$SRCROOT/bare\nback\\ slash\n"
          "sub/\nlast"));
  REQUIRE(ut::writeFile(out, "$(DERIVED_FILE_DIR)/o1\nrel out/o2\n"));

  for (auto &phase : p.project.buildPhases) {
    phase.second.inputPaths = {"./a/../b"};
    phase.second.outputPaths.clear();
    phase.second.inputFileListPaths = {
        ut::tmpDir() + "/x/.././in put.xcfilelist", "$(NOPE)"};
    phase.second.outputFileListPaths = {out};
  }

  const std::vector<plan::Step> steps =
      plan::planTarget(p.project, *target, p.settings.table, {});
  const plan::Step *run = findStep(steps, "PhaseScriptExecution");
  const plan::Step *writeIn =
      findStep(steps, "WriteAuxiliaryFile", "InputFileList-");
  const plan::Step *writeOut =
      findStep(steps, "WriteAuxiliaryFile", "OutputFileList-");
  REQUIRE(run && writeIn && writeOut);
  CHECK(writeIn < run && writeOut < run);

  const std::string dir = harness::projectDir("names");
  const std::string temp = p.settings.table.get("TARGET_TEMP_DIR");
  const std::string derived = p.settings.table.get("DERIVED_FILE_DIR");
  const auto resolved = [&temp](const std::string &type,
                                const std::string &name,
                                const std::string &path) {
    return temp + "/" + type + "FileList-91F622CB83A323D030F9A6EB-" + name +
           "-" + util::toHex(util::toBytes(crypto::md5(path))) +
           "-resolved.xcfilelist";
  };
  const std::string inList = resolved("Input", "in put", in);
  const std::string outList = resolved("Output", "out", out);
  CHECK_EQ(join(writeIn->outputs), inList);
  CHECK_EQ(join(writeOut->outputs), outList);
  CHECK_EQ(writeIn->content,
           dir + "/in1\n" + dir + "/in 2\n" + dir + "/in1 # no comment\n" +
               dir + "/\"quoted\"\n/x\n" + dir + "/~/home\n/slashes\n" +
               dir + "/in1\n" + dir + "/bare\n" + dir + "/back\\ slash\n" +
               dir + "/sub\n" + dir + "/last\n");
  CHECK_EQ(writeOut->content, derived + "/o1\n" + dir + "/rel out/o2\n");

  const std::vector<std::string> environment = {
      "SCRIPT_INPUT_FILE_0=" + dir + "/b",
      "SCRIPT_INPUT_FILE_COUNT=1",
      "SCRIPT_INPUT_FILE_LIST_0=" + inList,
      "SCRIPT_INPUT_FILE_LIST_1=",
      "SCRIPT_INPUT_FILE_LIST_COUNT=2",
      "SCRIPT_OUTPUT_FILE_COUNT=0",
      "SCRIPT_OUTPUT_FILE_LIST_0=" + outList,
      "SCRIPT_OUTPUT_FILE_LIST_COUNT=1"};
  CHECK_EQ(join(run->environment), join(environment));
  CHECK_EQ(run->outputs.size(), 2u);
  // The script, inputPaths, the files of the list and the two lists.
  CHECK_EQ(run->inputs.size(), 16u);
  CHECK(!run->always);
  CHECK_EQ(run->warning, "");
  CHECK_EQ(run->error, "");
}

TEST("a file list without files or that does not exist") {
  Planned p;
  makePlan("names", "names (Mac)", {{"ARCHS", "x86_64"}}, p);
  const project::Target *target = p.project.findTarget("names (Mac)");
  REQUIRE(target);
  const std::string list = ut::tmpDir() + "/out.xcfilelist";
  REQUIRE(ut::writeFile(list, "# nothing\n"));

  for (const std::string &path : {list, ut::tmpDir() + "/missing"}) {
    ut::Context context(path);

    for (auto &phase : p.project.buildPhases) {
      phase.second.outputPaths.clear();
      phase.second.outputFileListPaths = {path};
    }

    const std::vector<plan::Step> steps =
        plan::planTarget(p.project, *target, p.settings.table, {});
    const plan::Step *run = findStep(steps, "PhaseScriptExecution");
    REQUIRE(run);
    // The script has no outputs.
    CHECK(run->always);
    CHECK_CONTAINS(run->warning, "will be run during every build");
    CHECK_EQ(run->error, path == list
                             ? std::string()
                             : "Unable to load contents of file list: '" +
                                   path + "'");
  }
}

TEST("a source that a phase lists twice is compiled once") {
  Planned p;
  makePlan("tool", "tool", {{"ARCHS", "x86_64"}}, p);
  const project::Target *target = p.project.findTarget("tool");
  REQUIRE(target);

  for (auto &phase : p.project.buildPhases) {
    if (phase.second.type == project::SOURCES)
      phase.second.files.push_back(phase.second.files[0]);
  }

  std::vector<std::string> warnings;
  const std::vector<plan::Step> steps = plan::planTarget(
      p.project, *target, p.settings.table, {}, &warnings);
  size_t count = 0;

  for (const plan::Step &step : steps)
    count += step.kind == "CompileC";

  CHECK_EQ(count, 1u);
  const plan::Step *compile = findStep(steps, "CompileC");
  REQUIRE(compile);
  CHECK_CONTAINS(compile->outputs[0], "/main.o");
  REQUIRE(warnings.size() == 1);
  CHECK_CONTAINS(warnings[0], "Skipping duplicate build file");
}

TEST("the directory of the products can have spaces and quotes") {
  const std::string build = ut::tmpDir() + "/it's a build";
  Planned p;
  makePlan("tool", "tool", {{"ARCHS", "x86_64"}, {"SYMROOT", build},
                            {"LIBRARY_SEARCH_PATHS", "/l1 /l2"}}, p);
  const plan::Step *link = findStep(p.steps, "Ld");
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(link && compile);
  CHECK_CONTAINS(join(link->command), " -L" + build + "/Debug -L/l1 -L/l2 -F" +
                                          build + "/Debug -filelist ");
  CHECK_CONTAINS(join(compile->command),
                 " -I" + build + "/Debug/include -I");
  CHECK_CONTAINS(join(compile->command), " -F" + build + "/Debug ");
}

TEST("scripts, copy phases and per-file flags") {
  Planned p;
  makePlan("model", "tool", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("model");
  const std::string temp = dir + "/build/Model.build/Debug/tool.build";

  const plan::Step *script = findStep(p.steps, "WriteAuxiliaryFile",
                                      "Script-");
  REQUIRE(script);
  CHECK_EQ(script->title, temp + "/Script-50000000000000000000H005.sh");
  CHECK_EQ(script->content, "#!/bin/sh\necho \"#define VERSION 1\" > "
                            "\"$SCRIPT_OUTPUT_FILE_0\"\n\n");

  const plan::Step *run = findStep(p.steps, "PhaseScriptExecution");
  REQUIRE(run);
  CHECK_EQ(run->title, "Generate " + temp +
                           "/Script-50000000000000000000H005.sh");
  CHECK(run->barrier);
  // The phase has alwaysOutOfDate = 1.
  CHECK(run->always);
  CHECK_EQ(join(run->inputs),
           script->title + " " + dir + "/src/version.in");
  CHECK_EQ(join(run->outputs), temp + "/DerivedSources/version.h");
  CHECK_EQ(join(run->environment),
           "SCRIPT_INPUT_FILE_0=" + dir + "/src/version.in " +
               "SCRIPT_OUTPUT_FILE_0=" + temp +
               "/DerivedSources/version.h SCRIPT_INPUT_FILE_COUNT=1 "
               "SCRIPT_INPUT_FILE_LIST_COUNT=0 SCRIPT_OUTPUT_FILE_COUNT=1 "
               "SCRIPT_OUTPUT_FILE_LIST_COUNT=0");

  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  const std::string command = join(compile->command);
  CHECK_CONTAINS(command, " -DDEBUG=1 -DMODEL=1 -fasm-blocks -g ");
  CHECK_CONTAINS(command, " -DMAIN=1 -Wno-unused -MMD ");

  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_CONTAINS(join(link->command),
                 " -lutil -lz -Xlinker -no_adhoc_codesign -o ");

  // The man page goes to /usr/share/man/man1 only when installing.
  CHECK(!findStep(p.steps, "Copy"));

  Planned install;
  makePlan("model", "tool",
           {{"ARCHS", "x86_64"}, {"DEPLOYMENT_POSTPROCESSING", "YES"}},
           install);
  const plan::Step *copy = findStep(install.steps, "Copy");
  REQUIRE(copy);
  CHECK_EQ(join(copy->command),
           "builtin-copy -exclude .DS_Store -exclude CVS -exclude .svn "
           "-exclude .git -exclude .hg -strip-unsigned-binaries "
           "-strip-deterministic -strip-tool strip -resolve-src-symlinks "
           "-remove-static-executable " +
               dir + "/build/Debug/tool /tmp/Model.dst/usr/share/man/man1");
}

TEST("no header maps without USE_HEADERMAP") {
  Planned p;
  makePlan("tool", "tool", {{"USE_HEADERMAP", "NO"}, {"ARCHS", "arm64"}}, p);
  CHECK(!findStep(p.steps, "WriteAuxiliaryFile", ".hmap"));
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_NOT_CONTAINS(join(compile->command), "hmap");
}

TEST("architectures") {
  settings::Table table;
  table.push("ARCHS", "x86_64 arm64 i386");
  table.push("VALID_ARCHS", "arm64 x86_64");
  CHECK_EQ(join(plan::getArchs(table)), "x86_64 arm64");

  settings::Assignment assignment;
  REQUIRE(settings::parseKey("FLAG[arch=arm64]", /*xcconfig=*/false,
                             assignment));
  assignment.value = "arm";
  table.push(assignment);
  const settings::Table arm = plan::getArchSettings(table, "arm64");
  CHECK_EQ(arm.get("CURRENT_ARCH"), "arm64");
  CHECK_EQ(arm.get("FLAG"), "arm");
  CHECK(!table.isDefined("FLAG"));
}

TEST("arguments are quoted as in Apple's build log") {
  CHECK_EQ(plan::quotePlanArgument("-fmessage-length=0"),
           "-fmessage-length\\=0");
  CHECK_EQ(plan::quotePlanArgument("Run Script"), "Run\\ Script");
  CHECK_EQ(plan::quotePlanArgument("/a/b_c-d.e@f:g+h,i%j"),
           "/a/b_c-d.e@f:g+h,i%j");
  CHECK_EQ(plan::quotePlanArgument("a\"b'c$d"), "a\\\"b\\'c\\$d");
  CHECK_EQ(plan::quotePlanArgument(""), "");
  CHECK_EQ(plan::quotePlanArgument("a\tb"), "a\\\tb");
  CHECK_EQ(plan::quotePlanArgument("a\\b"), "a\\\\b");
  CHECK_EQ(plan::quotePlanArgument("\xc3\xa4"), "\xc3\xa4");
}

TEST("the text of a step") {
  plan::Step step;
  step.kind = "Ld";
  step.title = "/b/tool normal x86_64";
  step.dir = "/src/my tool";
  step.command = {"xcrun", "clang", "-DX=1"};
  CHECK_EQ(plan::formatStep(step, "tool", "tool"),
           "Ld /b/tool normal x86_64 (in target 'tool' from project "
           "'tool')\n"
           "    cd /src/my\\ tool\n"
           "    xcrun clang -DX\\=1\n"
           "\n");
}

namespace {

// The arguments of builtin-copy up to the source, as in Apple's log.
const char *const CopyOptions =
    "builtin-copy -exclude .DS_Store -exclude CVS -exclude .svn "
    "-exclude .git -exclude .hg -strip-unsigned-binaries "
    "-strip-deterministic -strip-tool strip -resolve-src-symlinks ";

std::string titlesOf(const std::vector<plan::Step> &steps,
                     const std::string &kind, size_t cut) {
  std::string text;

  for (const plan::Step &step : steps) {
    if (step.kind == kind)
      text += step.title.substr(cut) + ",";
  }

  return text;
}

} // unnamed namespace

TEST("the steps of an app") {
  Planned p;
  makePlan("app", "app", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("app");
  const std::string wrapper = dir + "/build/Debug/app.app";

  CHECK_EQ(titlesOf(p.steps, "MkDir", dir.size() + 13),
           "app.app,app.app/Contents,app.app/Contents/MacOS,"
           "app.app/Contents/Resources,");
  CHECK_EQ(titlesOf(p.steps, "CreateBuildDirectory", 0), "");

  const plan::Step *info = findStep(p.steps, "ProcessInfoPlistFile");
  REQUIRE(info);
  CHECK_EQ(info->title, wrapper + "/Contents/Info.plist " + dir +
                            "/Info.plist");
  CHECK_EQ(join(info->command),
           "builtin-infoPlistUtility " + dir +
               "/Info.plist -producttype "
               "com.apple.product-type.application -genpkginfo " +
               wrapper + "/Contents/PkgInfo -expandbuildsettings -platform "
                         "macosx -o " +
               wrapper + "/Contents/Info.plist");

  const plan::Step *data = findStep(p.steps, "CpResource");
  REQUIRE(data);
  CHECK_EQ(data->title, wrapper + "/Contents/Resources/data.txt " + dir +
                            "/data.txt");
  CHECK_EQ(join(data->command), CopyOptions + dir + "/data.txt " + wrapper +
                                    "/Contents/Resources");

  const plan::Step *strings =
      findStep(p.steps, "CopyStringsFile", "/en.lproj/");
  REQUIRE(strings);
  CHECK_EQ(strings->title,
           wrapper + "/Contents/Resources/en.lproj/Localizable.strings " +
               dir + "/en.lproj/Localizable.strings");
  CHECK_EQ(join(strings->command),
           "builtin-copyStrings --validate --outputencoding UTF-16 "
           "--outfilename Localizable.strings --outdir " +
               wrapper + "/Contents/Resources/en.lproj -- " + dir +
               "/en.lproj/Localizable.strings");
  CHECK(findStep(p.steps, "CopyStringsFile", "/de.lproj/"));

  CHECK_EQ(p.steps.back().kind, "Touch");
  CHECK_EQ(p.steps.back().title, wrapper);
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_EQ(link->title, wrapper + "/Contents/MacOS/app normal");
}

// Turns the Resources phase of app into a Copy Files phase to
// Resources/Sub and plans app again.
std::vector<plan::Step> planCopyFiles(Planned &p) {
  for (auto &phase : p.project.buildPhases) {
    if (phase.second.type != project::RESOURCES)
      continue;

    phase.second.type = project::COPY_FILES;
    phase.second.dstSubfolderSpec = 7; // Resources
    phase.second.dstPath = "Sub";
  }

  return plan::planTarget(p.project, *p.project.findTarget("app"),
                          p.settings.table, {});
}

TEST("the rules for property lists and strings files") {
  // The formats are those of the platform.
  Planned p;
  makePlan("app", "app", {{"SDKROOT", "iphonesimulator"}}, p);
  const plan::Step *strings = findStep(p.steps, "CopyStringsFile");
  REQUIRE(strings);
  CHECK_CONTAINS(join(strings->command), "--outputencoding binary ");

  // Copy Files phases use the rules only with this setting.
  makePlan("app", "app", {}, p);
  CHECK(!findStep(planCopyFiles(p), "CopyStringsFile"));
  Planned other;
  makePlan("app", "app",
           {{"APPLY_RULES_IN_COPY_FILES", "YES"},
            {"PLIST_FILE_OUTPUT_FORMAT", "binary"}},
           other);

  // data.txt becomes a property list.
  for (auto &ref : other.project.fileReferences) {
    if (ref.second.path == "data.txt")
      ref.second.path = "data.plist";
  }

  const std::vector<plan::Step> steps = planCopyFiles(other);
  CHECK(findStep(steps, "CopyStringsFile"));
  const plan::Step *list = findStep(steps, "CopyPlistFile");
  REQUIRE(list);
  const std::string dir = harness::projectDir("app");
  CHECK_EQ(join(list->command),
           "builtin-copyPlist --convert binary1 --outdir " + dir +
               "/build/Debug/app.app/Contents/Resources/Sub -- " + dir +
               "/data.plist");

  // A file is signed by its type, not a bundle that no target builds.
  for (const char *type : {"compiled.mach-o.dylib", "wrapper.plug-in"}) {
    for (auto &ref : other.project.fileReferences) {
      if (ref.second.path == "data.plist" || ref.second.path == "data.x") {
        ref.second.path = "data.x";
        ref.second.lastKnownFileType = type;
        ref.second.explicitFileType.clear();
      }
    }

    for (auto &file : other.project.buildFiles)
      file.second.attributes = {"CodeSignOnCopy"};

    CHECK_EQ(findStep(planCopyFiles(other), "CodeSign", "/Sub/data.x") !=
                 nullptr,
             std::string(type) == "compiled.mach-o.dylib");
  }
}

TEST("EXCLUDED_SOURCE_FILE_NAMES and INCLUDED_SOURCE_FILE_NAMES") {
  // The resources of app that Xcode copies: d(ata.txt), e(n.lproj) and
  // de.lproj (D).
  static const struct {
    const char *excluded;
    const char *included;
    const char *copied;
  } Cases[] = {
      {"*.txt", "", "eD"},
      {"DATA.TXT", "", "deD"},
      {"Localizable.strings", "", "d"},
      {"en.lproj/Localizable.strings", "", "dD"},
      {"*.lproj/*", "", "d"},
      {"en.lproj", "", "deD"},
      {"/data.txt", "", "deD"},
      {"$(SRCROOT)/data.txt", "", "eD"},
      {"*", "*.txt", "d"},
      {"data.txt de.lproj/*", "", "e"},
      {"", "*.txt", "deD"},
  };

  for (const auto &c : Cases) {
    Planned p;
    makePlan("app", "app",
             {{"EXCLUDED_SOURCE_FILE_NAMES", c.excluded},
              {"INCLUDED_SOURCE_FILE_NAMES", c.included}},
             p);
    std::string copied;
    copied += findStep(p.steps, "CpResource", "/data.txt") ? "d" : "";
    copied += findStep(p.steps, "CopyStringsFile", "/en.lproj/") ? "e" : "";
    copied += findStep(p.steps, "CopyStringsFile", "/de.lproj/") ? "D" : "";
    CHECK_EQ(copied, c.copied);
  }

  Planned p;
  makePlan("app", "app", {{"EXCLUDED_SOURCE_FILE_NAMES", "*.m *.c"}}, p);
  CHECK(!findStep(p.steps, "CompileC"));
}

// Measured with a tool with Swift and C sources for arm64 and x86_64, Xcode
// 27.3.
TEST("sources that are excluded for one architecture") {
  static const struct {
    std::vector<std::pair<std::string, std::string>> settings;
    const char *archs; // for which the source is compiled
  } Cases[] = {
      {{{"EXCLUDED_SOURCE_FILE_NAMES[arch=x86_64]", "*.c"}}, "arm64 "},
      {{{"EXCLUDED_SOURCE_FILE_NAMES", "*.c"},
        {"INCLUDED_SOURCE_FILE_NAMES[arch=x86_64]", "main.c"}},
       "x86_64 "},
      {{{"EXCLUDED_SOURCE_FILE_NAMES[arch=ppc]", "*.c"}}, "arm64 x86_64 "},
  };

  for (const auto &c : Cases) {
    Planned p;
    makePlan("tool", "tool", {{"ARCHS", "arm64 x86_64"}}, p);

    for (const auto &setting : c.settings) {
      settings::Assignment assignment;
      REQUIRE(settings::parseKey(setting.first, /*xcconfig=*/false,
                                 assignment));
      assignment.value = setting.second;
      p.settings.table.push(assignment);
    }

    const std::map<std::string, graph::TargetProduct> products;
    p.steps = plan::planTarget(p.project, *p.project.findTarget("tool"),
                               p.settings.table, products);
    std::string archs;

    for (const std::string arch : {"arm64", "x86_64"}) {
      const plan::Step *list = findStep(p.steps, "WriteAuxiliaryFile",
                                        "/" + arch + "/tool.LinkFileList");
      REQUIRE(list);
      const bool compiled =
          findStep(p.steps, "CompileC", " normal " + arch + " ");
      CHECK_EQ(!list->content.empty(), compiled);
      archs += compiled ? arch + " " : "";
    }

    CHECK_EQ(archs, c.archs);
  }
}

TEST("SHALLOW_BUNDLE = YES for macOS") {
  Planned p;
  makePlan("app", "app", {{"SHALLOW_BUNDLE", "YES"}}, p);
  const std::string wrapper =
      harness::projectDir("app") + "/build/Debug/app.app";
  const plan::Step *info = findStep(p.steps, "ProcessInfoPlistFile");
  REQUIRE(info);
  CHECK_CONTAINS(info->title, wrapper + "/Info.plist ");
  CHECK(findStep(p.steps, "CpResource", wrapper + "/data.txt "));
  makePlan("framework", "MyFW", {{"SHALLOW_BUNDLE", "YES"}}, p);
  CHECK(!findStep(p.steps, "SymLink"));
}

TEST("a localized group in a Copy Files phase") {
  // The files of the group are copied, not the folder that the group is in.
  Planned p;
  makePlan("app", "app", {{"ARCHS", "x86_64"}}, p);

  const std::vector<plan::Step> steps = planCopyFiles(p);
  const std::string dir = harness::projectDir("app");
  const std::string sub =
      dir + "/build/Debug/app.app/Contents/Resources/Sub/";
  std::string copied;

  for (const plan::Step &step : steps) {
    if (step.kind == "Copy")
      copied += step.title.substr(sub.size()) + ",";
  }

  CHECK_EQ(copied, "data.txt " + dir + "/data.txt,"
                   "en.lproj/Localizable.strings " + dir +
                       "/en.lproj/Localizable.strings,"
                       "de.lproj/Localizable.strings " + dir +
                       "/de.lproj/Localizable.strings,");
}

TEST("GENERATE_PKGINFO_FILE") {
  // The default is YES only for applications.
  Planned p;
  makePlan("framework", "MyFW", {{"GENERATE_PKGINFO_FILE", "YES"}}, p);
  const plan::Step *info = findStep(p.steps, "ProcessInfoPlistFile");
  REQUIRE(info);
  CHECK_CONTAINS(join(info->command), "/MyFW.framework/PkgInfo ");
  makePlan("app", "app", {{"GENERATE_PKGINFO_FILE", "NO"}}, p);
  info = findStep(p.steps, "ProcessInfoPlistFile");
  REQUIRE(info);
  CHECK_NOT_CONTAINS(join(info->command), "-genpkginfo");
}

TEST("a framework without an Info.plist is not signed") {
  Planned p;
  makePlan("framework", "MyFW",
           {{"INFOPLIST_FILE", ""}, {"GENERATE_INFOPLIST_FILE", "NO"}}, p);
  CHECK(findStep(p.steps, "Ld"));
  CHECK(!findStep(p.steps, "CodeSign"));
}

TEST("no dSYM without debugging symbols") {
  Planned p;
  makePlan("ios-app", "ios-app",
           {{"DEBUG_INFORMATION_FORMAT", "dwarf-with-dsym"}}, p);
  CHECK(findStep(p.steps, "GenerateDSYMFile"));
  makePlan("ios-app", "ios-app",
           {{"DEBUG_INFORMATION_FORMAT", "dwarf-with-dsym"},
            {"GCC_GENERATE_DEBUGGING_SYMBOLS", "NO"}},
           p);
  CHECK(!findStep(p.steps, "GenerateDSYMFile"));

  // Nor for a relocatable object.
  makePlan("ios-app", "ios-app",
           {{"DEBUG_INFORMATION_FORMAT", "dwarf-with-dsym"},
            {"MACH_O_TYPE", "mh_object"}},
           p);
  CHECK(!findStep(p.steps, "GenerateDSYMFile"));
}

TEST("an iOS app requires its architecture") {
  // As in the build log of Apple's xcodebuild 26.6 for ios-app.
  Planned p;
  makePlan("ios-app", "ios-app", {}, p);
  const std::string dir = harness::projectDir("ios-app");
  const std::string wrapper = dir + "/build/Debug-iphoneos/ios-app.app";
  const plan::Step *info = findStep(p.steps, "ProcessInfoPlistFile");
  REQUIRE(info);
  CHECK_EQ(join(info->command),
           "builtin-infoPlistUtility " + dir +
               "/Info.plist -producttype "
               "com.apple.product-type.application -genpkginfo " +
               wrapper + "/PkgInfo -expandbuildsettings -format binary "
                         "-platform iphoneos -requiredArchitecture arm64 -o " +
               wrapper + "/Info.plist");

  // As in Apple's log of ios-arch.
  makePlan("ios-app", "ios-app", {{"ARCHS", "arm64 arm64e"}}, p);
  info = findStep(p.steps, "ProcessInfoPlistFile");
  REQUIRE(info);
  CHECK_CONTAINS(join(info->command), " -requiredArchitecture arm64 -o ");

  // Frameworks as well.
  makePlan("framework", "MyFW", {{"SDKROOT", "iphoneos"}}, p);
  info = findStep(p.steps, "ProcessInfoPlistFile");
  REQUIRE(info);
  CHECK_CONTAINS(join(info->command), " -requiredArchitecture arm64 -o ");
  CHECK_NOT_CONTAINS(join(info->command), "arm64e");
}

TEST("a copied framework is copied and signed again in every build") {
  Planned p;
  makePlan("multi-target", "App", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("multi-target");
  const std::string wrapper = dir + "/build/Debug/App.app";
  const std::string core = wrapper + "/Contents/Frameworks/Core.framework";

  const plan::Step *embed =
      findStep(p.steps, "Copy", "/Contents/Frameworks/Core.framework ");
  REQUIRE(embed);
  CHECK_EQ(join(embed->command),
           "builtin-copy -exclude .DS_Store -exclude CVS -exclude .svn "
           "-exclude .git -exclude .hg -exclude Headers -exclude "
           "PrivateHeaders -exclude Modules -exclude *.tbd "
           "-strip-unsigned-binaries -strip-deterministic -strip-tool strip "
           "-resolve-src-symlinks -remove-static-executable " +
               dir + "/build/Debug/Core.framework " + wrapper +
               "/Contents/Frameworks");
  // Apple's second build without changes copies and signs Core.framework
  // and processes the Info.plist of App again (multi-target, embed).
  CHECK(embed->always);

  const plan::Step *sign = findStep(p.steps, "CodeSign", "Core.framework");
  REQUIRE(sign);
  CHECK_EQ(sign->title, core + "/Versions/A");
  CHECK_EQ(join(sign->command),
           "codesign --force --sign - --timestamp=none "
           "--preserve-metadata=identifier,entitlements,flags "
           "--generate-entitlement-der "
               "--strip-disallowed-xattrs " +
               core + "/Versions/A");

  // The subfolder of a Copy Files phase is not made by a MkDir.
  const plan::Step *extra = findStep(p.steps, "Copy", "/extras/extra.txt ");
  REQUIRE(extra);
  CHECK_EQ(join(extra->command),
           std::string(CopyOptions) + "-remove-static-executable " + dir +
               "/App/extra.txt " + wrapper + "/Contents/Resources/extras");
  CHECK_EQ(titlesOf(p.steps, "MkDir", dir.size() + 13),
           "App.app,App.app/Contents,App.app/Contents/MacOS,"
           "App.app/Contents/Frameworks,App.app/Contents/Resources,");

  const plan::Step *info = findStep(p.steps, "ProcessInfoPlistFile");
  REQUIRE(info);
  CHECK_CONTAINS(join(info->command),
                 " -platform macosx -scanforprivacyfile " + core + " -o ");
  CHECK(info->always);
  CHECK(!extra->always);
}

TEST("the signature of a copy follows the copying target") {
  // Measured with Xcode 27.3 and a framework that copies tools.
  Planned p;
  makePlan("multi-target", "App",
           {{"ARCHS", "x86_64"},
            {"ENABLE_HARDENED_RUNTIME", "YES"},
            {"DEPLOYMENT_POSTPROCESSING", "YES"}},
           p);
  const plan::Step *sign = findStep(p.steps, "CodeSign", "Core.framework");
  REQUIRE(sign);
  CHECK_CONTAINS(join(sign->command),
                 "codesign --force --sign - -o runtime "
                 "--preserve-metadata=identifier,entitlements,flags ");
}

TEST("only an app lists the XPC services for the privacy files") {
  // Measured with Xcode 27.3 for an app and a framework.
  for (const char *type : {"com.apple.product-type.application",
                           "com.apple.product-type.framework"}) {
    Planned p;
    makePlan("app", "app", {{"PRODUCT_TYPE", type}}, p);

    for (auto &ref : p.project.fileReferences) {
      if (ref.second.path == "data.txt")
        ref.second.path = "data.xpc";
    }

    const std::vector<plan::Step> steps = planCopyFiles(p);
    const plan::Step *info = findStep(steps, "ProcessInfoPlistFile");
    REQUIRE(info);
    CHECK_EQ(join(info->command).find("data.xpc") != std::string::npos,
             std::string(type) == "com.apple.product-type.application");
  }
}

TEST("an empty Compile Sources phase with versioning still links") {
  // As measured with Xcode 27.3.
  for (const char *versioning : {"apple-generic", ""}) {
    Planned p;
    makePlan("framework", "MyFW",
             {{"VERSIONING_SYSTEM", versioning},
              {"CURRENT_PROJECT_VERSION", "1"}},
             p);

    for (auto &phase : p.project.buildPhases) {
      if (phase.second.type == project::SOURCES)
        phase.second.files.clear();
    }

    const std::vector<plan::Step> steps = plan::planTarget(
        p.project, *p.project.findTarget("MyFW"), p.settings.table, {});
    CHECK_EQ(findStep(steps, "Ld") != nullptr, *versioning != '\0');
    CHECK_EQ(findStep(steps, "CompileC", "MyFW_vers") != nullptr,
             *versioning != '\0');
  }
}

TEST("a framework links its XPCServices folder") {
  Planned p;
  makePlan("framework", "MyFW", {}, p);

  for (auto &phase : p.project.buildPhases) {
    if (phase.second.type != project::RESOURCES)
      continue;

    phase.second.type = project::COPY_FILES;
    phase.second.dstSubfolderSpec = project::PRODUCTS_DIRECTORY;
    phase.second.dstPath = "$(CONTENTS_FOLDER_PATH)/XPCServices";
  }

  const std::vector<plan::Step> steps = plan::planTarget(
      p.project, *p.project.findTarget("MyFW"), p.settings.table, {});
  CHECK(findStep(steps, "SymLink", "/MyFW.framework/XPCServices "));
}

TEST("the headers of a library go below the products directory") {
  Planned p;
  makePlan("dylib", "dyn", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("dylib");
  const plan::Step *header = findStep(p.steps, "CpHeader");
  REQUIRE(header);
  CHECK_EQ(header->title,
           dir + "/build/Debug/usr/local/include/dyn.h " + dir + "/dyn.h");
  CHECK_EQ(join(header->command),
           CopyOptions + dir + "/dyn.h " + dir +
               "/build/Debug/usr/local/include");
  CHECK(!findStep(p.steps, "MkDir"));

  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_CONTAINS(join(link->command),
                 " -Xlinker -no_adhoc_codesign -compatibility_version 1 "
                 "-current_version 1.2.3 -o ");
}

TEST("the options of a Release build") {
  Planned p;
  makePlan("tool", "tool",
           {{"ARCHS", "x86_64"}, {"GCC_OPTIMIZATION_LEVEL", "s"},
            {"DEBUG_INFORMATION_FORMAT", "dwarf-with-dsym"}},
           p);
  const std::string dir = harness::projectDir("tool");
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_NOT_CONTAINS(join(link->command), "-no_deduplicate");

  const plan::Step *dsym = findStep(p.steps, "GenerateDSYMFile");
  REQUIRE(dsym);
  CHECK_EQ(dsym->title, dir + "/build/Debug/tool.dSYM " + dir +
                            "/build/Debug/tool");
  CHECK_EQ(join(dsym->command), "xcrun dsymutil " + dir +
                                    "/build/Debug/tool -o " + dir +
                                    "/build/Debug/tool.dSYM");
  CHECK(findStep(p.steps, "CodeSign"));
}

TEST("the products directory is in front of HEADER_SEARCH_PATHS") {
  Planned p;
  makePlan("tool", "tool",
           {{"ARCHS", "x86_64"}, {"HEADER_SEARCH_PATHS", "/x/inc"}}, p);
  const std::string dir = harness::projectDir("tool");
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_CONTAINS(join(compile->command),
                 " -I" + dir + "/build/Debug/include -I/x/inc -I");
}

// Apple's log of the objcxx-asm project names the objects of plain.c and
// plain.cpp after the MD5 of the path of each source.
TEST("sources with the same name get the MD5 of their path") {
  Planned p;
  makePlan("objcxx-asm", "objcxx-asm", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("objcxx-asm");
  const std::string objects = dir + "/build/objcxx-asm.build/Debug/"
                                    "objcxx-asm.build/Objects-normal/x86_64/";

  for (const char *name : {"plain.c", "plain.cpp"}) {
    ut::Context context(name);
    const std::string source = dir + "/" + name;
    const std::string object =
        objects + "plain-" +
        util::toHex(util::toBytes(crypto::md5(source))) + ".o";
    const plan::Step *compile = findStep(p.steps, "CompileC", source + " ");
    REQUIRE(compile);
    CHECK_EQ(join(compile->outputs), object);
    CHECK_CONTAINS(join(compile->command), " -o " + object);
  }

  const plan::Step *main = findStep(p.steps, "CompileC", "/main.mm ");
  REQUIRE(main);
  CHECK_EQ(join(main->outputs), objects + "main.o");
}

TEST("the prefix header is included in C sources") {
  // GCC_PREFIX_HEADER is relative to the project directory. The order of
  // -include in front of -MMD is not measured.
  Planned p;
  makePlan("prefix-header", "prefix", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("prefix-header");
  const plan::Step *main = findStep(p.steps, "CompileC", "/main.c ");
  REQUIRE(main);
  CHECK_CONTAINS(join(main->command),
                 " -include " + dir + "/Support/prefix-Prefix.pch -MMD ");
  CHECK_CONTAINS(join(main->inputs), dir + "/Support/prefix-Prefix.pch");

  const plan::Step *assembly = findStep(p.steps, "CompileC", "/add.s ");
  REQUIRE(assembly);
  CHECK_NOT_CONTAINS(join(assembly->command), " -include ");
}

TEST("a framework without its umbrella header gets no module map") {
  // As in the build logs of Apple's xcodebuild 26.6 for frameworks with
  // DEFINES_MODULE = YES and no public <name>.h (genplist and embed).
  Planned p;
  makePlan("module-maps", "Bare", {{"ARCHS", "x86_64"}}, p);
  CHECK(!findStep(p.steps, "WriteAuxiliaryFile", "module.modulemap"));
  CHECK(!findStep(p.steps, "Copy", "module.modulemap"));

  // Xcode warns at the end of the build.
  std::vector<std::string> warnings;
  plan::planTarget(p.project, *p.project.findTarget("Bare"),
                   p.settings.table, {}, &warnings);
  REQUIRE(warnings.size() == 1u);
  CHECK_EQ(warnings[0], p.project.path + ": warning: DEFINES_MODULE was "
                        "set, but no umbrella header could be found to "
                        "generate the module map (in target 'Bare' from "
                        "project 'module-maps')");

  makePlan("module-maps", "Kit", {{"ARCHS", "x86_64"}}, p);
  CHECK(findStep(p.steps, "WriteAuxiliaryFile", "module.modulemap"));
  CHECK(findStep(p.steps, "Copy", "/Modules/module.modulemap "));
  plan::planTarget(p.project, *p.project.findTarget("Kit"), p.settings.table,
                   {}, &warnings);
  CHECK(warnings.empty());
}

TEST("the overlay maps the product headers of frameworks to the sources") {
  // The layout of the overlay as in Apple's all-product-headers.yaml of the
  // framework project (1018 bytes with the paths of the Mac).
  Planned p;
  makePlan("module-maps", "user", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("module-maps");
  const std::string products = dir + "/build/Debug";
  const plan::Step *overlay = findStep(p.steps, "WriteAuxiliaryFile",
                                       "/all-product-headers.yaml");
  REQUIRE(overlay);
  CHECK(overlay->global);
  CHECK_EQ(overlay->title,
           dir + "/build/module-maps.build/Debug/module-maps-" +
               util::toHex(util::toBytes(
                   crypto::md5(dir + "/module-maps.xcodeproj"))) +
               "-VFS/all-product-headers.yaml");
  CHECK_EQ(overlay->dir, dir + "/module-maps.xcodeproj");
  const auto file = [](const std::string &name, const std::string &path) {
    return "{\"external-contents\":\"" + path + "\",\"name\":\"" + name +
           "\",\"type\":\"file\"}";
  };
  const auto root = [](const std::string &name, const std::string &files) {
    return "{\"contents\":[" + files + "],\"name\":\"" + name +
           "\",\"type\":\"directory\"}";
  };
  CHECK_EQ(
      overlay->content,
      "{\"case-sensitive\":\"false\",\"roots\":[" +
          root(products + "/Bare.framework/Headers",
               file("BareThing.h", dir + "/Bare/BareThing.h")) +
          "," +
          root(products + "/Kit.framework/Headers",
               file("Kit.h", dir + "/Kit/Kit.h") + "," +
                   file("KitCore.h", dir + "/Kit/Core/KitCore.h") + "," +
                   file("KitPart.h", dir + "/Kit/Parts/KitPart.h")) +
          "," +
          root(products + "/Kit.framework/Modules",
               file("module.modulemap",
                    dir + "/build/module-maps.build/Debug/Kit.build/"
                          "module.modulemap")) +
          "," +
          root(products + "/Kit.framework/PrivateHeaders",
               file("KitPrivate.h", dir + "/Kit/KitPrivate.h")) +
          "],\"version\":0}");

  // The tool defines no module, but the frameworks built with it do.
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_CONTAINS(join(compile->command),
                 "-all-non-framework-target-headers.hmap -ivfsoverlay " +
                     overlay->title + " -iquote ");
}

TEST("the overlay of a project without product headers has no roots") {
  Planned p;
  makePlan("tool", "tool", {}, p);
  const plan::Step *overlay = findStep(p.steps, "WriteAuxiliaryFile",
                                       "/all-product-headers.yaml");
  REQUIRE(overlay);
  CHECK_EQ(overlay->content,
           "{\"case-sensitive\":\"false\",\"roots\":[],\"version\":0}");
}

TEST("without a module in the project, there is no overlay in the flags") {
  // As in Apple's log of multi-target, which has a framework without
  // DEFINES_MODULE.
  Planned p;
  makePlan("multi-target", "App", {{"ARCHS", "x86_64"}}, p);
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_CONTAINS(join(compile->command), "-all-target-headers.hmap ");
  CHECK_NOT_CONTAINS(join(compile->command), "-ivfsoverlay");

  // Nor for a target that compiles without modules.
  makePlan("framework", "MyFW", {{"CLANG_ENABLE_MODULES", "NO"}}, p);
  compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_NOT_CONTAINS(join(compile->command), "-ivfsoverlay");
}

TEST("products are copied under the name that their target gives them") {
  Planned p;
  makePlan("multi-target", "App",
           {{"ARCHS", "x86_64"}, {"PRODUCT_NAME", "$(TARGET_NAME)-x"}}, p);
  const std::string dir =
      harness::projectDir("multi-target") + "/build/Debug";
  const plan::Step *embed = findStep(p.steps, "Copy", "Core");
  REQUIRE(embed);
  CHECK_CONTAINS(join(embed->command),
                 " " + dir + "/Core-x.framework " + dir +
                     "/App-x.app/Contents/Frameworks");
}

TEST("spaces of paths in titles") {
  // As in Apple's log of names: the spaces of the paths in a title are
  // escaped, the parentheses are not; write-file escapes both.
  Planned p;
  makePlan("names", "names (Mac)", {{"ARCHS", "x86_64"}}, p);
  const std::string temp = harness::projectDir("names") +
                           "/build/names.build/Debug/names\\ (Mac).build";
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_EQ(compile->title.substr(0, temp.size()), temp);
  const plan::Step *list = findStep(p.steps, "WriteAuxiliaryFile",
                                    ".LinkFileList");
  REQUIRE(list);
  CHECK_CONTAINS(plan::formatStep(*list, "names (Mac)", "names"),
                 "    write-file " + harness::projectDir("names") +
                     "/build/names.build/Debug/names\\ \\(Mac\\).build/");
}

TEST("Objective-C for a simulator") {
  // As in Apple's log of ios-app with -sdk iphonesimulator and
  // CODE_SIGNING_ALLOWED = NO.
  Planned p;
  makePlan("ios-app", "ios-app",
           {{"ARCHS", "x86_64"}, {"SDKROOT", "iphonesimulator"}}, p,
           "Release");
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_CONTAINS(join(compile->command),
                 " -fvisibility=hidden -fobjc-abi-version=2 "
                 "-fobjc-legacy-dispatch -iquote ");
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_CONTAINS(join(link->command),
                 "_lto.o -Xlinker -objc_abi_version -Xlinker 2 -Xlinker "
                 "-dependency_info ");
  CHECK_NOT_CONTAINS(join(link->command), "-no_adhoc_codesign");
}

TEST("definitions that are not used in precompiled headers") {
  Planned p;
  makePlan("prefix-header", "prefix",
           {{"ARCHS", "x86_64"},
            {"GCC_PREPROCESSOR_DEFINITIONS_NOT_USED_IN_PRECOMPS",
             "TESTING VERSION=2"}},
           p);
  const plan::Step *main = findStep(p.steps, "CompileC", "/main.c ");
  REQUIRE(main);
  // As in Apple's log: after the prefix header, before -MMD.
  CHECK_CONTAINS(join(main->command),
                 "/Support/prefix-Prefix.pch -DTESTING -DVERSION=2 -MMD ");
}

TEST("a generated Info.plist and the Info.plist section of a tool") {
  // As in Apple's log of genplist.
  Planned p;
  makePlan("genplist", "GenApp", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("genplist");
  const std::string temp = dir + "/build/genplist.build/Debug";
  const std::string app = dir + "/build/Debug/GenApp.app";
  const plan::Step *empty =
      findStep(p.steps, "WriteAuxiliaryFile", "/empty-GenApp.plist");
  REQUIRE(empty);
  CHECK_EQ(empty->title, temp + "/GenApp.build/empty-GenApp.plist");
  CHECK_EQ(empty->content.size(), 181u);
  const plan::Step *info = findStep(p.steps, "ProcessInfoPlistFile");
  REQUIRE(info);
  CHECK_EQ(join(info->command),
           "builtin-infoPlistUtility " + empty->title +
               " -producttype com.apple.product-type.application "
               "-genpkginfo " +
               app + "/Contents/PkgInfo -expandbuildsettings -platform "
                     "macosx -o " +
               app + "/Contents/Info.plist");

  makePlan("genplist", "GenTool", {{"ARCHS", "arm64 x86_64"}}, p);
  const std::string tool = temp + "/GenTool.build";
  info = findStep(p.steps, "ProcessInfoPlistFile", "/x86_64/");
  REQUIRE(info);
  CHECK_EQ(join(info->command),
           "builtin-infoPlistUtility " + tool +
               "/empty-GenTool.plist -producttype "
               "com.apple.product-type.tool -expandbuildsettings -platform "
               "macosx -o " +
               tool + "/Objects-normal/x86_64/Processed-Info.plist");
  CHECK(findStep(p.steps, "ProcessInfoPlistFile", "/arm64/"));
  const plan::Step *link = findStep(p.steps, "Ld", " x86_64");
  REQUIRE(link);
  CHECK_CONTAINS(join(link->command),
                 "_dependency_info.dat -sectcreate __TEXT __info_plist " +
                     tool + "/Objects-normal/x86_64/Processed-Info.plist ");
  CHECK_CONTAINS(join(link->inputs),
                 tool + "/Objects-normal/x86_64/Processed-Info.plist");
}

TEST("entitlements of the sandbox, the hardened runtime and none") {
  // As in Apple's logs of the configurations of the entitle project.
  Planned p;
  makePlan("tool", "tool",
           {{"ARCHS", "x86_64"},
            {"PRODUCT_BUNDLE_IDENTIFIER", "org.example.tool"},
            {"WRAPPER_EXTENSION", "unused"},
            {"ENABLE_APP_SANDBOX", "YES"},
            {"ENABLE_HARDENED_RUNTIME", "YES"}},
           p);
  const plan::Step *packaging = findStep(p.steps, "ProcessProductPackaging");
  REQUIRE(packaging);
  CHECK_CONTAINS(packaging->content,
                 "\t<key>com.apple.application-identifier</key>\n"
                 "\t<string>org.example.tool</string>\n"
                 "\t<key>com.apple.security.app-sandbox</key>\n\t<true/>\n");
  const plan::Step *sign = findStep(p.steps, "CodeSign");
  REQUIRE(sign);
  CHECK_CONTAINS(join(sign->command),
                 "codesign --force --sign - -o runtime --entitlements ");

  // The settings of the sandbox (measured with an app and a tool).
  makePlan("tool", "tool",
           {{"ARCHS", "x86_64"},
            {"ENABLE_APP_SANDBOX", "YES"},
            {"ENABLE_USER_SELECTED_FILES", "readonly"},
            {"ENABLE_FILE_ACCESS_DOWNLOADS_FOLDER", "readwrite"},
            {"ENABLE_FILE_ACCESS_MUSIC_FOLDER", "YES"},
            {"RUNTIME_EXCEPTION_ALLOW_JIT", "YES"},
            {"ENABLE_OUTGOING_NETWORK_CONNECTIONS", "YES"},
            {"ENABLE_RESOURCE_ACCESS_CAMERA", "YES"}},
           p);
  packaging = findStep(p.steps, "ProcessProductPackaging");
  REQUIRE(packaging);

  for (const char *name : {"app-sandbox", "device.camera", "network.client",
                           "files.user-selected.read-only",
                           "files.downloads.read-write", "cs.allow-jit"})
    CHECK_CONTAINS(packaging->content,
                   std::string("\t<key>com.apple.security.") + name +
                       "</key>\n\t<true/>\n");

  CHECK_NOT_CONTAINS(packaging->content, "assets.music");

  // With a file, a tool gets no application identifier.
  makePlan("tool", "tool",
           {{"ARCHS", "x86_64"},
            {"PRODUCT_BUNDLE_IDENTIFIER", "org.example.tool"},
            {"CODE_SIGN_ENTITLEMENTS",
             harness::projectDir("app") + "/app.entitlements"}},
           p);
  packaging = findStep(p.steps, "ProcessProductPackaging");
  REQUIRE(packaging);
  CHECK_NOT_CONTAINS(packaging->content, "application-identifier");

  // Without the setting, the identifier is that of the Info.plist.
  const std::string info = ut::tmpDir() + "/Info.plist";
  REQUIRE(ut::writeFile(info, "{ CFBundleIdentifier = \"org.x.y\"; }"));
  makePlan("tool", "tool",
           {{"PRODUCT_BUNDLE_IDENTIFIER", ""}, {"INFOPLIST_FILE", info}}, p);
  packaging = findStep(p.steps, "ProcessProductPackaging");
  REQUIRE(packaging);
  CHECK_CONTAINS(packaging->content, "<string>org.x.y</string>");

  // Debugging is not allowed in a product to install, whatever the file
  // of the project says.
  const std::string file = ut::tmpDir() + "/debug.entitlements";
  REQUIRE(ut::writeFile(
      file, "<plist><dict><key>com.apple.security.get-task-allow</key>"
            "<true/><key>k</key><true/></dict></plist>"));

  for (const char *keep : {"NO", "YES"}) {
    makePlan("app", "app",
             {{"CODE_SIGN_ENTITLEMENTS", file},
              {"DEPLOYMENT_POSTPROCESSING", "YES"},
              {"ENTITLEMENTS_DONT_REMOVE_GET_TASK_ALLOW", keep}},
             p);
    packaging = findStep(p.steps, "ProcessProductPackaging");
    REQUIRE(packaging);
    CHECK_EQ(packaging->content.find("get-task-allow") != std::string::npos,
             std::string(keep) == "YES");
  }

  // An app without base entitlements and without a file has none.
  makePlan("app", "app",
           {{"ARCHS", "x86_64"},
            {"CODE_SIGN_ENTITLEMENTS", ""},
            {"CODE_SIGN_INJECT_BASE_ENTITLEMENTS", "NO"}},
           p);
  CHECK(!findStep(p.steps, "ProcessProductPackaging"));
  CHECK(!findStep(p.steps, "WriteAuxiliaryFile", "/Entitlements.plist"));
  sign = findStep(p.steps, "CodeSign");
  REQUIRE(sign);
  CHECK_NOT_CONTAINS(join(sign->command), "--entitlements");
}

TEST("references in a file with entitlements") {
  const std::string file = ut::tmpDir() + "/e.plist";
  REQUIRE(ut::writeFile(
      file, "<plist version=\"1.0\"><dict>"
            "<key>keychain-access-groups</key><array>"
            "<string>$(AppIdentifierPrefix)$(CFBundleIdentifier)</string>"
            "</array><key>$(PRODUCT_NAME)</key><string>a$(UNDEFINED)b"
            "</string><key>com.apple.security.get-task-allow</key><false/>"
            "</dict></plist>"));
  Planned p;
  makePlan("tool", "tool",
           {{"ARCHS", "x86_64"},
            {"PRODUCT_BUNDLE_IDENTIFIER", "org.example.tool"},
            {"CODE_SIGN_ENTITLEMENTS", file}},
           p);
  const plan::Step *packaging = findStep(p.steps, "ProcessProductPackaging");
  REQUIRE(packaging);
  CHECK_CONTAINS(packaging->content,
                 "<dict>\n\t<key>com.apple.security.get-task-allow</key>\n"
                 "\t<false/>\n\t<key>keychain-access-groups</key>\n"
                 "\t<array>\n\t\t<string>org.example.tool</string>\n"
                 "\t</array>\n\t<key>tool</key>\n\t<string>ab</string>\n");
}

TEST("the entitlements of an app for a simulator") {
  // They go into sections of the executable; the signature gets none.
  const std::string file = ut::tmpDir() + "/e.plist";
  REQUIRE(ut::writeFile(
      file, "<plist version=\"1.0\"><dict>"
            "<key>com.apple.security.app-sandbox</key><true/>"
            "<key>com.apple.security.application-groups</key>"
            "<string>g</string>"
            "<key>com.apple.security.hardened-process</key><true/>"
            "<key>k</key><string>$(AppIdentifierPrefix)k</string>"
            "</dict></plist>"));
  Planned p;
  makePlan("ios-app", "ios-app",
           {{"SDKROOT", "iphonesimulator"},
            {"ENABLE_HARDENED_RUNTIME", "YES"},
            {"CODE_SIGNING_ALLOWED", "YES"},
            {"CODE_SIGN_IDENTITY", ""},
            {"PRODUCT_BUNDLE_IDENTIFIER", "org.example.app"},
            {"CODE_SIGN_ENTITLEMENTS", file}},
           p);
  const plan::Step *simulated = nullptr;
  const plan::Step *signedOnes = nullptr;

  for (const plan::Step &step : p.steps) {
    if (step.kind == "ProcessProductPackaging")
      (join(step.outputs).find("-Simulated.xcent") != std::string::npos
           ? simulated
           : signedOnes) = &step;
  }

  REQUIRE(simulated);
  REQUIRE(signedOnes);
  CHECK_CONTAINS(signedOnes->content, "<dict/>");
  CHECK_CONTAINS(simulated->content,
                 "<dict>\n\t<key>application-identifier</key>\n"
                 "\t<string>FAKETEAMID.org.example.app</string>\n"
                 "\t<key>com.apple.security.application-groups</key>\n"
                 "\t<string>g</string>\n"
                 "\t<key>com.apple.security.hardened-process</key>\n"
                 "\t<true/>\n\t<key>k</key>\n"
                 "\t<string>FAKETEAMID.k</string>\n</dict>");
  CHECK_CONTAINS(join(findStep(p.steps, "CodeSign")->command),
                 "codesign --force --sign - --entitlements ");
  const std::string path = join(simulated->outputs);
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_CONTAINS(join(link->command),
                 "-Xlinker -sectcreate -Xlinker __TEXT -Xlinker "
                 "__entitlements -Xlinker " + path +
                     " -Xlinker -sectcreate -Xlinker __TEXT -Xlinker "
                     "__ents_der -Xlinker " + path +
                     ".der -framework UIKit -Xlinker -no_adhoc_codesign");
}

TEST("the search paths of searchpaths") {
  // As in Apple's log of searchpaths, whose configuration Debug sets the
  // search paths without $(inherited).
  Planned p;
  makePlan("searchpaths", "searchpaths", {{"ARCHS", "x86_64"}}, p);
  const std::string dir = harness::projectDir("searchpaths");
  const std::string products = dir + "/build/Debug";
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_CONTAINS(join(compile->command),
                 " -F" + products + " -F" + dir + "/fw -MMD ");
  // USER_HEADER_SEARCH_PATHS follows the header maps.
  CHECK_CONTAINS(join(compile->command),
                 "/searchpaths-project-headers.hmap -iquote " + dir +
                     "/inc2 -I" + products + "/include ");
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_CONTAINS(join(link->command), " -L" + products + " -L" + dir +
                                          "/lib -F" + products + " -F" +
                                          dir + "/fw -filelist ");
}

TEST("system headers in directories that are searched already") {
  static const struct {
    const char *user;
    const char *header;
    const char *system;
    const char *flags;
  } Cases[] = {
      {"", "inc", "inc other", " -Iinc -isystem other "},
      {"inc", "", "inc other/", " -isystem other "},
      {"", "", "inc other inc", " -isystem inc -isystem other -I"},
      {"", "inc/", "inc", "/include -Iinc -I"},
  };

  for (const auto &c : Cases) {
    Planned p;
    makePlan("tool", "tool",
             {{"USER_HEADER_SEARCH_PATHS", c.user},
              {"HEADER_SEARCH_PATHS", c.header},
              {"SYSTEM_HEADER_SEARCH_PATHS", c.system}},
             p);
    const plan::Step *compile = findStep(p.steps, "CompileC");
    REQUIRE(compile);
    CHECK_CONTAINS(join(compile->command), c.flags);
  }
}

TEST("a recursive search path") {
  // Apple's log of the configuration Recursive of searchpaths has -Iinc,
  // -Ffw and -Llib for $(SRCROOT)/inc/** and the others, relative to the
  // project directory. The directories below inc and the directories that
  // EXCLUDED_RECURSIVE_SEARCH_PATH_SUBDIRECTORIES excludes are not
  // measured.
  Planned p;
  makePlan("searchpaths", "searchpaths", {{"ARCHS", "x86_64"}}, p,
           "Recursive");
  const std::string products =
      harness::projectDir("searchpaths") + "/build/Recursive";
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_CONTAINS(join(compile->command),
                 " -I" + products +
                     "/include -Iinc -Iinc/sub -Iinc/sub/deeper -I");
  CHECK_CONTAINS(join(compile->command), " -F" + products + " -Ffw -MMD ");
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_CONTAINS(join(link->command),
                 " -L" + products + " -Llib -F" + products + " -Ffw ");
}

TEST("search paths are passed without . and ..") {
  // As Apple's xcodebuild 27.3 passes these entries, which it does also for
  // paths that do not exist. "dir/.." and "./" are left out, "." stays.
  Planned p;
  makePlan("tool", "tool",
           {{"ALWAYS_SEARCH_USER_PATHS", "NO"},
            {"HEADER_SEARCH_PATHS",
             "../other/../x dir/../../y dir/.. ./ a//b/ /t/./q/../r . ./dir/"},
            {"SYSTEM_HEADER_SEARCH_PATHS", "dir/../sys"},
            {"FRAMEWORK_SEARCH_PATHS", "dir/../fw"},
            {"LIBRARY_SEARCH_PATHS", "dir/../lib"},
            {"GCC_PREFIX_HEADER", "$(SRCROOT)/dir/../version.h"}},
           p);
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  const std::string command = join(compile->command);
  CHECK_CONTAINS(command,
                 "/include -I../x -I../y -Ia/b -I/t/r -I. -Idir -isystem sys ");
  CHECK_CONTAINS(command, " -Ffw ");
  CHECK_CONTAINS(command, " -include " + harness::projectDir("tool") +
                              "/version.h ");
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_CONTAINS(join(link->command), " -Llib ");
}

TEST("a relative recursive search path starts at the project directory") {
  Planned p;
  makePlan("searchpaths", "searchpaths",
           {{"ARCHS", "x86_64"}, {"HEADER_SEARCH_PATHS", "x/../inc/**"}}, p);
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_CONTAINS(join(compile->command), " -Iinc -Iinc/sub -Iinc/sub/deeper ");
}

TEST("linker options of link-opts") {
  // The options between -filelist and -object_path_lto in Apple's logs of
  // the configurations of link-opts.
  const struct {
    const char *configuration;
    const char *tool;
    const char *dylib;
  } cases[] = {
      {"Map", "-Xlinker -map -Xlinker <temp>/lo-tool-LinkMap-normal-arm64.txt",
       "-install_name @rpath/liblo-dyn.dylib -Xlinker -map -Xlinker "
       "<temp>/lo-dyn-LinkMap-normal-arm64.txt"},
      {"NoPie", "-Xlinker -no_pie",
       "-Xlinker -no_pie -install_name @rpath/liblo-dyn.dylib"},
      {"NoExports", "-Xlinker -no_exported_symbols",
       "-Xlinker -no_exported_symbols -install_name @rpath/liblo-dyn.dylib"},
      {"ExportsFile", "-exported_symbols_list <dir>/exports.txt",
       "-exported_symbols_list <dir>/exports.txt -install_name "
       "@rpath/liblo-dyn.dylib"},
      {"UnexportsFile", "-unexported_symbols_list <dir>/unexports.txt",
       "-unexported_symbols_list <dir>/unexports.txt -install_name "
       "@rpath/liblo-dyn.dylib"},
  };
  const std::string dir = harness::projectDir("link-opts");

  for (const auto &entry : cases) {
    ut::Context context(entry.configuration);
    const std::string build = dir + "/build/link-opts.build/" +
                              entry.configuration + "/";

    for (const char *target : {"lo-tool", "lo-dyn"}) {
      Planned p;
      makePlan("link-opts", target, {{"ARCHS", "arm64"}}, p,
               entry.configuration);
      const plan::Step *link = findStep(p.steps, "Ld");
      REQUIRE(link);
      std::string expected =
          std::string(target) == "lo-tool" ? entry.tool : entry.dylib;
      const std::string temp = build + target + ".build";
      size_t pos;

      while ((pos = expected.find("<temp>")) != std::string::npos)
        expected.replace(pos, 6, temp);

      while ((pos = expected.find("<dir>")) != std::string::npos)
        expected.replace(pos, 5, dir);

      CHECK_CONTAINS(join(link->command), ".LinkFileList " + expected +
                                              " -Xlinker -object_path_lto ");
    }
  }
}

TEST("all linker options of link-opts at once") {
  // As in Apple's log of the configuration StripDylib of link-opts with
  // LD_NO_PIE=YES LD_EXPORT_SYMBOLS=NO EXPORTED_SYMBOLS_FILE=exports.txt
  // UNEXPORTED_SYMBOLS_FILE=unexports.txt on the command line: -no_pie
  // after the symbol lists, whose relative paths stay as they are.
  Planned p;
  makePlan("link-opts", "lo-dyn",
           {{"ARCHS", "arm64"},
            {"LD_NO_PIE", "YES"},
            {"LD_EXPORT_SYMBOLS", "NO"},
            {"EXPORTED_SYMBOLS_FILE", "exports.txt"},
            {"UNEXPORTED_SYMBOLS_FILE", "unexports.txt"}},
           p, "StripDylib");
  const plan::Step *link = findStep(p.steps, "Ld");
  REQUIRE(link);
  CHECK_CONTAINS(join(link->command),
                 ".LinkFileList -Xlinker -no_exported_symbols "
                 "-exported_symbols_list exports.txt "
                 "-unexported_symbols_list unexports.txt -Xlinker -no_pie "
                 "-install_name ");
  CHECK_CONTAINS(join(link->inputs),
                 harness::projectDir("link-opts") + "/exports.txt");
}

TEST("a static library for one architecture") {
  // As in Apple's log of the configuration Arm64Only of link-opts: the
  // archive goes to the products, and the title has no architecture.
  Planned p;
  makePlan("link-opts", "lo-lib", {{"ARCHS", "arm64"}}, p);
  const plan::Step *libtool = findStep(p.steps, "Libtool");
  REQUIRE(libtool);
  CHECK_EQ(libtool->title, harness::projectDir("link-opts") +
                               "/build/Debug/liblo-lib.a normal");
  CHECK(!findStep(p.steps, "CreateUniversalBinary"));
}

TEST("the symbol lists of a static library") {
  // Libtool gets them after -filelist, as in Apple's logs of the
  // configurations ExportsFile and UnexportsFile of link-opts.
  const std::string dir = harness::projectDir("link-opts");

  for (const char *configuration : {"ExportsFile", "UnexportsFile"}) {
    ut::Context context(configuration);
    Planned p;
    makePlan("link-opts", "lo-lib", {{"ARCHS", "arm64"}}, p, configuration);
    const plan::Step *libtool = findStep(p.steps, "Libtool");
    REQUIRE(libtool);
    const std::string file = std::string(configuration) == "ExportsFile"
                                 ? "-exported_symbols_list " + dir +
                                       "/exports.txt"
                                 : "-unexported_symbols_list " + dir +
                                       "/unexports.txt";
    CHECK_CONTAINS(join(libtool->command),
                   "lo-lib.LinkFileList " + file + " -dependency_info ");
  }
}

TEST("the flags of assembler and Objective-C++ sources") {
  // As in Apple's log of objcxx-asm.
  Planned p;
  makePlan("objcxx-asm", "objcxx-asm", {{"ARCHS", "arm64"}}, p);
  const plan::Step *assembler = findStep(p.steps, "CompileC", "/lower.s ");
  REQUIRE(assembler);
  const std::string command = join(assembler->command);
  CHECK_NOT_CONTAINS(command, "-std=");
  CHECK_NOT_CONTAINS(command, " -fmodules ");
  CHECK_NOT_CONTAINS(command, "pointer-sign");
  CHECK_CONTAINS(command, " -Wno-semicolon-before-method-body -gmodules "
                          "-fpascal-strings ");

  const plan::Step *objcxx = findStep(p.steps, "CompileC", "/main.mm ");
  REQUIRE(objcxx);
  CHECK_CONTAINS(join(objcxx->command),
                 " -Wno-return-type -Wno-implicit-atomic-properties "
                 "-Wno-objc-interface-ivars -Wno-arc-repeated-use-of-weak "
                 "-Wno-non-virtual-dtor -Wno-overloaded-virtual "
                 "-Wno-exit-time-destructors ");
  CHECK_CONTAINS(join(objcxx->command),
                 " -Wno-deprecated-implementations -Wno-c++11-extensions ");
}

TEST("bundles and frameworks get the entitlements of their file") {
  // As in Apple's log of ent-types; without the file they get none.
  const std::string dir = harness::projectDir("ent-types");

  for (const char *target : {"EtBundle", "EtFw"}) {
    ut::Context context(target);
    Planned p;
    makePlan("ent-types", target, {{"ARCHS", "arm64"}}, p);
    const plan::Step *packaging =
        findStep(p.steps, "ProcessProductPackaging");
    REQUIRE(packaging);
    CHECK_EQ(join(packaging->inputs), dir + "/ent.entitlements");
    CHECK_NOT_CONTAINS(packaging->content, "application-identifier");
    CHECK_NOT_CONTAINS(packaging->content, "get-task-allow");
    const plan::Step *sign = findStep(p.steps, "CodeSign");
    REQUIRE(sign);
    CHECK_CONTAINS(join(sign->command), " --entitlements ");

    makePlan("ent-types", target,
             {{"ARCHS", "arm64"}, {"CODE_SIGN_ENTITLEMENTS", ""}}, p);
    CHECK(!findStep(p.steps, "ProcessProductPackaging"));
  }
}

TEST("a source of a preprocessed type is compiled in its language") {
  Planned p;
  makePlan("prefix-header", "prefix", {{"ARCHS", "x86_64"}}, p);
  const plan::Step *compile = findStep(p.steps, "CompileC", "/pre.c ");
  REQUIRE(compile);
  CHECK_CONTAINS(compile->title, " normal x86_64 c com.apple.");
  CHECK_CONTAINS(join(compile->command), "xcrun clang -x c ");
}

TEST("the platform filters of build files") {
  // As in Apple's logs of filters: platformFilter = ios keeps ios.c to
  // iOS and its simulator; platformFilter = macos does not keep mac.c to
  // macOS (tvOS and visionOS build it, too).
  Planned p;
  makePlan("filters", "filters", {{"ARCHS", "x86_64"}}, p);
  CHECK(findStep(p.steps, "CompileC", "/common.c "));
  CHECK(findStep(p.steps, "CompileC", "/mac.c "));
  CHECK(!findStep(p.steps, "CompileC", "/ios.c "));

  for (const char *sdk : {"iphoneos", "iphonesimulator", "appletvos"}) {
    ut::Context context(sdk);
    Planned other;
    makePlan("filters", "filters", {{"SDKROOT", sdk}}, other);
    CHECK(findStep(other.steps, "CompileC", "/common.c "));
    CHECK(findStep(other.steps, "CompileC", "/mac.c "));
    CHECK_EQ(findStep(other.steps, "CompileC", "/ios.c ") != nullptr,
             std::string(sdk) != "appletvos");
  }
}

TEST("the files of a synchronized folder are compiled and copied") {
  // FwSrc of the sync-folders project: ios_only.m is limited to iOS, the
  // explicit file type makes typed.dat a C source, Raw is copied as a folder,
  // and Info.plist and extra.txt are exceptions of the target.
  Planned p;
  makePlan("sync-folders", "Fw", {{"ARCHS", "arm64"}}, p);
  const std::string dir = harness::projectDir("sync-folders");
  const std::string objects = dir + "/build/sync-folders.build/Debug/"
                                    "Fw.build/Objects-normal/arm64/";
  const std::string resources =
      dir + "/build/Debug/Fw.framework/Versions/A/Resources/";
  std::string compiled, copied, strings;

  for (const plan::Step &step : p.steps) {
    const std::string first = step.title.substr(0, step.title.find(' '));

    if (step.kind == "CompileC")
      compiled += first.substr(objects.size()) + ",";
    else if (step.kind == "CpResource")
      copied += first.substr(resources.size()) + ",";
    else if (step.kind == "CopyStringsFile")
      strings += first.substr(resources.size()) + ",";
  }

  CHECK_EQ(compiled, "impl.o,typed.o,");
  CHECK_EQ(copied, "p.txt,Raw,res.json,zz-res.txt,");
  CHECK_EQ(strings, "en.lproj/Localizable.strings,"
                    "de.lproj/Localizable.strings,");
}

TEST("a product to install is stripped before it is signed") {
  const std::string path = "/build/Debug/tool";
  Planned p;
  makePlan("tool", "tool", {{"DEPLOYMENT_POSTPROCESSING", "YES"}}, p);
  const std::string tool = harness::projectDir("tool") + path;
  const plan::Step *strip = findStep(p.steps, "Strip");
  REQUIRE(strip);
  CHECK_EQ(join(strip->command), "xcrun strip -D " + tool);
  // As Apple's xcodebuild 27.3: the owner and mode are set only for a
  // product in the place of an installation.
  CHECK_CONTAINS(kinds(p.steps), "Strip,CodeSign");
  const plan::Step *sign = findStep(p.steps, "CodeSign");
  REQUIRE(sign);
  CHECK_NOT_CONTAINS(join(sign->command), "--timestamp");

  makePlan("tool", "tool", {{"DEPLOYMENT_POSTPROCESSING", "YES"},
                            {"DEPLOYMENT_LOCATION", "YES"}}, p);
  CHECK_CONTAINS(kinds(p.steps),
                 "Strip,SetOwnerAndGroup,SetMode,CodeSign");

  makePlan("tool", "tool", {{"DEPLOYMENT_POSTPROCESSING", "YES"},
                            {"STRIP_STYLE", "non-global"},
                            {"STRIPFLAGS", "-T"}}, p);
  strip = findStep(p.steps, "Strip");
  REQUIRE(strip);
  CHECK_EQ(join(strip->command), "xcrun strip -D -x -T " + tool);

  makePlan("tool", "tool", {{"DEPLOYMENT_POSTPROCESSING", "YES"},
                            {"STRIP_INSTALLED_PRODUCT", "NO"}}, p);
  CHECK(!findStep(p.steps, "Strip"));
}

TEST("the generated source of the apple-generic versioning system") {
  Planned p;
  makePlan("tool", "tool", {{"VERSIONING_SYSTEM", "apple-generic"},
                            {"CURRENT_PROJECT_VERSION", "1.2.3"},
                            {"VERSION_INFO_PREFIX", "pre_"}}, p);
  const std::string temp =
      harness::projectDir("tool") + "/build/tool.build/Debug/tool.build";
  const plan::Step *source = findStep(p.steps, "WriteAuxiliaryFile",
                                      "/DerivedSources/tool_vers.c");
  REQUIRE(source);
  CHECK_EQ(source->content,
           " extern const unsigned char pre_toolVersionString[];\n"
           " extern const double pre_toolVersionNumber;\n"
           "\n"
           " const unsigned char pre_toolVersionString[] __attribute__ "
           "((used)) = \"@(#)PROGRAM:tool  PROJECT:tool-1.2.3\" \"\\n\";\n"
           " const double pre_toolVersionNumber __attribute__ ((used)) = "
           "(double)1.2;\n");
  CHECK(findStep(p.steps, "CompileC", "/arm64/tool_vers.o " + temp +
                                          "/DerivedSources/tool_vers.c"));
  const plan::Step *list =
      findStep(p.steps, "WriteAuxiliaryFile", "arm64/tool.LinkFileList");
  REQUIRE(list);
  CHECK_CONTAINS(list->content, temp + "/Objects-normal/arm64/tool_vers.o\n");

  // Without a version and with a version without a dot.
  makePlan("tool", "tool", {{"VERSIONING_SYSTEM", "apple-generic"},
                            {"CURRENT_PROJECT_VERSION", ""}}, p);
  source = findStep(p.steps, "WriteAuxiliaryFile", "tool_vers.c");
  REQUIRE(source);
  CHECK_CONTAINS(source->content, "= (double)0.;");
  makePlan("tool", "tool", {{"VERSIONING_SYSTEM", "apple-generic"},
                            {"CURRENT_PROJECT_VERSION", "7"}}, p);
  source = findStep(p.steps, "WriteAuxiliaryFile", "tool_vers.c");
  REQUIRE(source);
  CHECK_CONTAINS(source->content, "= (double)7.;");
}

TEST("the module maps of a project replace the generated one") {
  Planned p;
  makePlan("framework", "MyFW", {{"MODULEMAP_FILE", "my.modulemap"},
                                 {"MODULEMAP_PRIVATE_FILE", "/x/p.modulemap"},
                                 {"DEFINES_MODULE", "YES"}}, p);
  const std::string dir = harness::projectDir("framework");
  const std::string temp = p.settings.table.get("TARGET_TEMP_DIR");
  const plan::Step *step =
      findStep(p.steps, "Copy", temp + "/module.modulemap ");
  REQUIRE(step);
  CHECK_CONTAINS(join(step->command),
                 " -resolve-src-symlinks -rename " + dir + "/my.modulemap " +
                     temp + "/module.modulemap");
  CHECK(findStep(p.steps, "Copy",
                 temp + "/module.private.modulemap /x/p.modulemap"));
  CHECK(findStep(p.steps, "Copy", "/Versions/A/Modules/module.modulemap " +
                                      temp + "/module.modulemap"));
  CHECK(findStep(p.steps, "Copy", "/Modules/module.private.modulemap "));
  CHECK(!findStep(p.steps, "WriteAuxiliaryFile", "modulemap"));
}

// The dependency file of swiftc has the paths in the framework. Those that an
// overlay replaces change with every build.
TEST("the module maps that a Swift compile does not read itself") {
  Planned p;
  makePlan("swift-mixed", "Fw", {{"ARCHS", "arm64"},
                                 {"MODULEMAP_PRIVATE_FILE", "/x/p.modulemap"}},
           p);
  const std::string maps =
      harness::projectDir("swift-mixed") + "/build/Debug/Fw.framework/Modules";
  const plan::Step *step = findStep(p.steps, plan::SwiftCompileKind, "Fw ");
  REQUIRE(step);
  CHECK_EQ(join(step->mappedDependencies),
           maps + "/module.modulemap " + maps + "/module.private.modulemap");

  // The overlay of the project does not have the framework.
  const project::Target *target = p.project.findTarget("Fw");
  REQUIRE(target);
  const std::vector<plan::Step> steps = plan::planTarget(
      p.project, *target, p.settings.table, {}, nullptr, {});
  step = findStep(steps, plan::SwiftCompileKind, "Fw ");
  REQUIRE(step);
  CHECK_EQ(join(step->mappedDependencies), maps + "/module.modulemap");
}

TEST("the module maps of a project need DEFINES_MODULE") {
  Planned p;
  makePlan("framework", "MyFW", {{"MODULEMAP_FILE", "my.modulemap"},
                                 {"MODULEMAP_PRIVATE_FILE", "/x/p.modulemap"},
                                 {"DEFINES_MODULE", "NO"}}, p);
  CHECK(!findStep(p.steps, "Copy", "modulemap"));
  const std::string warning = " has no effect if DEFINES_MODULE is not set "
                              "(in target 'MyFW' from project 'framework')";
  const project::Target *target = p.project.findTarget("MyFW");
  REQUIRE(target);
  std::vector<std::string> warnings;
  plan::planTarget(p.project, *target, p.settings.table, {}, &warnings);
  CHECK_CONTAINS(join(warnings), "warning: MODULEMAP_FILE" + warning);
  CHECK_CONTAINS(join(warnings), "warning: MODULEMAP_PRIVATE_FILE" + warning);
}

TEST("Compile Sources As replaces the language of the sources") {
  Planned p;
  makePlan("tool", "tool", {{"GCC_INPUT_FILETYPE", "sourcecode.cpp.objcpp"}},
           p);
  const plan::Step *compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_EQ(compile->command[3], "objective-c++");
  makePlan("tool", "tool", {{"GCC_INPUT_FILETYPE", "automatic"}}, p);
  compile = findStep(p.steps, "CompileC");
  REQUIRE(compile);
  CHECK_EQ(compile->command[3], "c");
}
