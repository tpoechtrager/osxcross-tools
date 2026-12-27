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


// The project model (src/project/project.h), read from the hand-written
// project in tests/projects/model and from small inline projects.

#include <map>
#include <string>
#include <vector>

#include "project/project.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string modelPath() {
  return ut::sourceDir() + "/tests/projects/model/Model.xcodeproj";
}

project::Project model() {
  project::Project project;
  std::string error;
  REQUIRE(project::readProject(modelPath(), project, error));
  return project;
}

std::string join(const std::vector<std::string> &strings) {
  std::string text;

  for (const std::string &s : strings)
    text += (text.empty() ? "" : ",") + s;

  return text;
}

std::string located(const project::Project &project, const std::string &id) {
  project::Location location;

  if (!project::locate(project, id, location))
    return "none";

  return location.base + ":" + location.path;
}

// A project with the objects in 'objects' and a PBXProject "R".
std::string wrapObjects(const std::string &objects) {
  return "{ archiveVersion = 1; objectVersion = 77; rootObject = R;\n"
         "objects = {\n"
         "R = { isa = PBXProject; mainGroup = G; targets = (); };\n" +
         objects + "}; }";
}

std::string syncPath() {
  return ut::sourceDir() + "/tests/projects/sync-model/Sync.xcodeproj";
}

// The project of the exception sets is read without its folders, which do
// not exist.
bool parseSyncModel(project::Project &project, std::string &error) {
  std::string text;
  REQUIRE(ut::readFile(syncPath() + "/project.pbxproj", text));
  return project::parseProject(text, syncPath(), project, error);
}

std::string joinMap(const std::map<std::string, std::string> &map) {
  std::string text;

  for (const auto &entry : map)
    text += (text.empty() ? "" : ",") + entry.first + "=" + entry.second;

  return text;
}

std::string
joinStringsMap(const std::map<std::string, std::vector<std::string>> &map) {
  std::string text;

  for (const auto &entry : map)
    text += (text.empty() ? "" : ";") + entry.first + "=" + join(entry.second);

  return text;
}

} // unnamed namespace

TEST("the name, the directories and the versions of a project") {
  const project::Project &p = model();
  CHECK_EQ(p.name, "Model");
  CHECK_EQ(p.sourceDir, ut::sourceDir() + "/tests/projects/model");
  CHECK_EQ(p.sourceRoot(), p.sourceDir);
  CHECK_EQ(p.archiveVersion, "1");
  CHECK_EQ(p.objectVersion, "56");
  CHECK_EQ(p.id, "00000000000000000000R001");
  CHECK_EQ(p.developmentRegion, "en");
  CHECK_EQ(join(p.knownRegions), "en,Base");
  CHECK_EQ(p.compatibilityVersion, "Xcode 14.0");
  CHECK_EQ(p.attributes["LastUpgradeCheck"].string, "1600");
  CHECK(p.warnings.empty());
}

TEST("a trailing slash after the .xcodeproj") {
  project::Project p;
  std::string error;
  REQUIRE(project::readProject(modelPath() + "/", p, error));
  CHECK_EQ(p.name, "Model");
  CHECK_EQ(p.sourceDir, ut::sourceDir() + "/tests/projects/model");
}

TEST("targets in the order of the project") {
  const project::Project &p = model();
  std::vector<std::string> names;

  for (const project::Target *target : p.getTargets())
    names.push_back(target->name);

  CHECK_EQ(join(names), "tool,util,all");
  REQUIRE(p.findTarget("tool"));
  CHECK(!p.findTarget("Tool"));

  const project::Target &tool = *p.findTarget("tool");
  CHECK_EQ(tool.kind, project::NATIVE);
  CHECK_EQ(tool.productType, "com.apple.product-type.tool");
  CHECK_EQ(tool.productReference, "F0000000000000000000F011");
  CHECK_EQ(tool.buildPhases.size(), 4u);
  CHECK_EQ(join(tool.buildRules), "E0000000000000000000E001");
  CHECK_EQ(p.findTarget("all")->kind, project::AGGREGATE);
  CHECK_EQ(p.findTarget("all")->productType, "");
}

TEST("configurations of the project and of a target") {
  const project::Project &p = model();
  CHECK_EQ(join(p.getConfigurationNames()), "Debug,Release");
  CHECK_EQ(p.configurationLists.at(p.buildConfigurationList)
               .defaultConfigurationName,
           "Release");

  const project::BuildConfiguration *debug =
      p.findConfiguration(p.buildConfigurationList, "Debug");
  REQUIRE(debug);
  CHECK_EQ(debug->baseConfigurationReference, "F0000000000000000000F004");
  CHECK_EQ(debug->buildSettings["SDKROOT"].string, "macosx");
  CHECK_EQ(debug->buildSettings["GCC_PREPROCESSOR_DEFINITIONS"].size(), 2u);
  CHECK_EQ(debug->buildSettings.keys[0], "GCC_OPTIMIZATION_LEVEL");
  CHECK(!p.findConfiguration(p.buildConfigurationList, "Profile"));

  const project::Target &tool = *p.findTarget("tool");
  const project::BuildConfiguration *toolDebug =
      p.findConfiguration(tool.buildConfigurationList, "Debug");
  REQUIRE(toolDebug);
  CHECK_EQ(toolDebug->buildSettings["OTHER_LDFLAGS[arch=x86_64]"].string,
           "-Wl,-no_pie");
}

TEST("build phases and build files") {
  const project::Project &p = model();
  const project::Target &tool = *p.findTarget("tool");
  std::vector<project::PhaseType> types;

  for (const std::string &id : tool.buildPhases)
    types.push_back(p.buildPhases.at(id).type);

  REQUIRE(types.size() == 4u);
  CHECK_EQ(types[0], project::SHELL_SCRIPT);
  CHECK_EQ(types[1], project::SOURCES);
  CHECK_EQ(types[2], project::FRAMEWORKS);
  CHECK_EQ(types[3], project::COPY_FILES);

  const project::BuildPhase &script = p.buildPhases.at(tool.buildPhases[0]);
  CHECK_EQ(script.name, "Generate");
  CHECK_EQ(script.shellPath, "/bin/sh");
  CHECK_EQ(script.shellScript,
           "echo \"#define VERSION 1\" > \"$SCRIPT_OUTPUT_FILE_0\"\n");
  CHECK_EQ(join(script.inputPaths), "$(SRCROOT)/src/version.in");
  CHECK_EQ(join(script.outputPaths), "$(DERIVED_FILE_DIR)/version.h");
  CHECK(!script.showEnvVarsInLog);
  CHECK(script.alwaysOutOfDate);

  const project::BuildPhase &copy = p.buildPhases.at(tool.buildPhases[3]);
  CHECK_EQ(copy.dstPath, "/usr/share/man/man1/");
  CHECK_EQ(copy.dstSubfolderSpec, project::ABSOLUTE_PATH);
  CHECK(copy.runOnlyForDeploymentPostprocessing);

  const project::BuildPhase &sources = p.buildPhases.at(tool.buildPhases[1]);
  REQUIRE(sources.files.size() == 1u);
  const project::BuildFile &main = p.buildFiles.at(sources.files[0]);
  CHECK_EQ(main.fileRef, "F0000000000000000000F001");
  CHECK_EQ(main.compilerFlags, "-DMAIN=1 -Wno-unused");

  CHECK_EQ(join(p.buildFiles.at("B0000000000000000000B003").attributes),
           "Public");
  CHECK_EQ(join(p.buildFiles.at("B0000000000000000000B005").platformFilters),
           "macos");
}

TEST("build rules") {
  const project::Project p = model();
  const project::BuildRule &rule = p.buildRules.at("E0000000000000000000E001");
  CHECK_EQ(rule.compilerSpec, "com.apple.compilers.proxy.script");
  CHECK_EQ(rule.fileType, "pattern.proxy");
  CHECK_EQ(rule.filePatterns, "*.in");
  CHECK_EQ(join(rule.outputFiles), "$(DERIVED_FILE_DIR)/$(INPUT_FILE_BASE).c");
  CHECK(rule.runOncePerArchitecture);
}

TEST("target dependencies and their proxies") {
  const project::Project &p = model();
  const project::Target &tool = *p.findTarget("tool");
  REQUIRE(tool.dependencies.size() == 1u);

  const project::TargetDependency &dependency =
      p.targetDependencies.at(tool.dependencies[0]);
  CHECK_EQ(dependency.target, "A0000000000000000000T002");

  const project::ItemProxy &proxy = p.itemProxies.at(dependency.targetProxy);
  CHECK_EQ(proxy.containerPortal, p.id);
  CHECK_EQ(proxy.proxyType, 1);
  CHECK_EQ(proxy.remoteInfo, "util");
}

TEST("files and groups") {
  const project::Project &p = model();
  const project::FileReference &sources =
      p.fileReferences.at("G0000000000000000000G002");
  CHECK(sources.isGroup());
  CHECK_EQ(sources.parent, p.mainGroup);
  CHECK_EQ(sources.displayName(), "src");
  CHECK_EQ(p.fileReferences.at(p.mainGroup).parent, "");

  const project::FileReference &header =
      p.fileReferences.at("F0000000000000000000F003");
  CHECK(!header.isGroup());
  CHECK_EQ(header.fileType(), "sourcecode.c.h");
  CHECK_EQ(header.displayName(), "util.h");
  CHECK_EQ(header.parent, "G0000000000000000000G005");

  const project::FileReference &product =
      p.fileReferences.at("F0000000000000000000F010");
  CHECK_EQ(product.fileType(), "archive.ar");
  CHECK(p.fileReferences.at("V0000000000000000000V001").isGroup());
}

TEST("the location of files relative to groups and settings") {
  const project::Project &p = model();
  CHECK_EQ(located(p, "F0000000000000000000F001"), "SOURCE_ROOT:src/main.c");
  CHECK_EQ(located(p, "F0000000000000000000F003"),
           "SOURCE_ROOT:src/util/include/util.h");
  CHECK_EQ(located(p, "F0000000000000000000F004"),
           "SOURCE_ROOT:Config/Base.xcconfig");
  CHECK_EQ(located(p, "F0000000000000000000F005"), "SDKROOT:usr/lib/libz.tbd");
  CHECK_EQ(located(p, "F0000000000000000000F006"), ":/tmp/notes.txt");
  CHECK_EQ(located(p, "F0000000000000000000F007"),
           "SOURCE_ROOT:src/en.lproj/Localizable.strings");
  CHECK_EQ(located(p, "F0000000000000000000F010"),
           "BUILT_PRODUCTS_DIR:libutil.a");
  CHECK_EQ(located(p, "G0000000000000000000G003"), "SOURCE_ROOT:");
  CHECK_EQ(located(p, "nothing"), "none");
}

TEST("a group that is relative to a setting passes it on") {
  project::Project p;
  std::string error;
  REQUIRE(project::parseProject(
      wrapObjects("G = { isa = PBXGroup; children = (S); };\n"
                  "S = { isa = PBXGroup; children = (F); path = usr/lib;"
                  " sourceTree = SDKROOT; };\n"
                  "F = { isa = PBXFileReference; path = libz.tbd;"
                  " sourceTree = \"<group>\"; };\n"),
      "/p/P.xcodeproj", p, error));
  CHECK_EQ(located(p, "F"), "SDKROOT:usr/lib/libz.tbd");
}

TEST("an absolute reference without a path cannot be located") {
  project::Project p;
  std::string error;
  REQUIRE(project::parseProject(
      wrapObjects("G = { isa = PBXGroup; children = (F); sourceTree = "
                  "\"<group>\"; };\n"
                  "F = { isa = PBXFileReference; sourceTree = "
                  "\"<absolute>\"; };\n"),
      "/x/P.xcodeproj", p, error));
  CHECK_EQ(located(p, "F"), "none");
}

TEST("groups that contain each other cannot be located") {
  project::Project p;
  std::string error;
  REQUIRE(project::parseProject(
      wrapObjects("G = { isa = PBXGroup; children = (A); };\n"
                  "A = { isa = PBXGroup; children = (B); path = a; };\n"
                  "B = { isa = PBXGroup; children = (A); path = b; };\n"),
      "/p/P.xcodeproj", p, error));
  CHECK_EQ(located(p, "A"), "none");
  CHECK_EQ(located(p, "B"), "none");
}

TEST("projectDirPath moves the source root") {
  project::Project p;
  std::string error;
  REQUIRE(project::parseProject(
      "{ rootObject = R; objects = { R = { isa = PBXProject;"
      " projectDirPath = ../src; }; }; }",
      "/p/build/P.xcodeproj", p, error));
  CHECK_EQ(p.sourceRoot(), "/p/src");
}

TEST("unknown objects are kept and reported") {
  project::Project p;
  std::string error;
  REQUIRE(project::parseProject(
      wrapObjects("G = { isa = PBXGroup; children = (); };\n"
                  "X = { isa = PBXFutureThing; color = blue; };\n"
                  "Y = { isa = XCRemoteSwiftPackageReference;"
                  " repositoryURL = \"https://example.com/x\"; };\n"),
      "/p/P.xcodeproj", p, error));
  REQUIRE(p.objects.count("X"));
  CHECK_EQ(p.objects.at("X").isa, "PBXFutureThing");
  CHECK_EQ(p.objects.at("X").fields["color"].string, "blue");
  CHECK_EQ(p.objects.at("Y").fields["repositoryURL"].string,
           "https://example.com/x");
  CHECK_EQ(join(p.warnings), "object X has the unknown type 'PBXFutureThing'");
}

TEST("references to missing objects are reported") {
  project::Project p;
  std::string error;
  REQUIRE(project::parseProject(
      "{ rootObject = R; objects = {\n"
      "R = { isa = PBXProject; mainGroup = G; targets = (T, U); };\n"
      "G = { isa = PBXGroup; children = (M); };\n"
      "T = { isa = PBXNativeTarget; name = t; buildPhases = (P);"
      " buildConfigurationList = L; };\n"
      "P = { isa = PBXSourcesBuildPhase; files = (B); };\n"
      "B = { isa = PBXBuildFile; fileRef = F; };\n"
      "}; }",
      "/p/P.xcodeproj", p, error));
  CHECK_EQ(p.getTargets().size(), 1u);
  CHECK_CONTAINS(join(p.warnings), "group G lists the missing object M");
  CHECK_CONTAINS(join(p.warnings),
                 "the project refers to the missing object U");
  CHECK_CONTAINS(join(p.warnings), "target t refers to the missing object L");
  CHECK_CONTAINS(join(p.warnings),
                 "build file B refers to the missing object F");
  CHECK_EQ(p.warnings.size(), 4u);
}

TEST("a project as an XML property list") {
  project::Project p;
  std::string error;
  REQUIRE(project::parseProject(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<plist version=\"1.0\"><dict>\n"
      "<key>objectVersion</key><string>46</string>\n"
      "<key>rootObject</key><string>R</string>\n"
      "<key>objects</key><dict>\n"
      "<key>R</key><dict><key>isa</key><string>PBXProject</string>"
      "<key>targets</key><array><string>T</string></array></dict>\n"
      "<key>T</key><dict><key>isa</key><string>PBXLegacyTarget</string>"
      "<key>name</key><string>make</string>"
      "<key>buildToolPath</key><string>/usr/bin/make</string>"
      "<key>passBuildSettingsInEnvironment</key><integer>1</integer>"
      "</dict>\n"
      "</dict></dict></plist>\n",
      "/p/P.xcodeproj", p, error));
  REQUIRE(p.findTarget("make"));
  CHECK_EQ(p.findTarget("make")->kind, project::LEGACY);
  CHECK_EQ(p.findTarget("make")->buildToolPath, "/usr/bin/make");
  CHECK(p.findTarget("make")->passBuildSettingsInEnvironment);
}

TEST("errors") {
  project::Project p;
  std::string error;
  CHECK(!project::parseProject("{ a = ", "/p/P.xcodeproj", p, error));
  CHECK_EQ(error, "line 1: expected a value before the end");
  CHECK(!project::parseProject("(a)", "/p/P.xcodeproj", p, error));
  CHECK_EQ(error, "the property list is not a dictionary");
  CHECK(!project::parseProject("{ rootObject = R; }", "/p/P.xcodeproj", p,
                               error));
  CHECK_EQ(error, "the project has no objects");
  CHECK(!project::parseProject(
      "{ rootObject = R; objects = { R = { isa = PBXGroup; }; }; }",
      "/p/P.xcodeproj", p, error));
  CHECK_EQ(error, "the root object is not a PBXProject");
  CHECK(!project::readProject(ut::tmpDir() + "/No.xcodeproj", p, error));
  CHECK_EQ(error, "cannot read " + ut::tmpDir() +
                      "/No.xcodeproj/project.pbxproj");
}

TEST("the root group of a synchronized folder") {
  project::Project p;
  std::string error;
  REQUIRE(parseSyncModel(p, error));
  CHECK(p.warnings.empty());
  CHECK_EQ(p.objectVersion, "77");

  const project::FileReference &root =
      p.fileReferences["A0000000000000000000F001"];
  CHECK_EQ(root.isa, "PBXFileSystemSynchronizedRootGroup");
  CHECK_EQ(root.path, "Src");
  CHECK_EQ(root.parent, "A0000000000000000000G001");
  CHECK_EQ(join(root.exceptions),
           "A0000000000000000000E001,A0000000000000000000E002,"
           "A0000000000000000000E003");
  CHECK_EQ(joinMap(root.explicitFileTypes),
           "sub dir/other.dat=text,typed.dat=sourcecode.c.c");
  CHECK_EQ(join(root.explicitFolders), "Raw,sub dir/Raw 2");

  const project::FileReference &plain =
      p.fileReferences["A0000000000000000000F002"];
  CHECK(plain.exceptions.empty());
  CHECK(plain.explicitFileTypes.empty());
  CHECK(plain.explicitFolders.empty());
  CHECK_EQ(p.getTargets()[1]->fileSystemSynchronizedGroups.size(), 2u);
}

TEST("the exception set of a target") {
  project::Project p;
  std::string error;
  REQUIRE(parseSyncModel(p, error));
  CHECK_EQ(p.syncExceptionSets.size(), 3u);

  const project::SyncExceptionSet &set =
      p.syncExceptionSets["A0000000000000000000E001"];
  CHECK_EQ(set.id, "A0000000000000000000E001");
  CHECK(set.kind == project::SYNC_TARGET_EXCEPTIONS);
  CHECK_EQ(set.target, "A0000000000000000000T001");
  CHECK_EQ(set.buildPhase, "");
  CHECK_EQ(join(set.membershipExceptions), "excluded.c,sub dir/excluded 2.c");
  CHECK_EQ(join(set.publicHeaders), "Public.h,sub/Public2.h");
  CHECK_EQ(join(set.privateHeaders), "Private.h");
  CHECK_EQ(joinMap(set.additionalCompilerFlagsByRelativePath),
           "plain.c=-O0,sub dir/flags.c=-DONE=1 -DTWO=2");
  CHECK_EQ(joinStringsMap(set.attributesByRelativePath),
           "api.h=Public;b.h=Private,Project");
  CHECK_EQ(joinStringsMap(set.platformFiltersByRelativePath),
           "ios_only.m=ios,maccatalyst;mac.m=macos");
}

TEST("the exception set of a build phase") {
  project::Project p;
  std::string error;
  REQUIRE(parseSyncModel(p, error));

  const project::SyncExceptionSet &set =
      p.syncExceptionSets["A0000000000000000000E002"];
  CHECK(set.kind == project::SYNC_PHASE_EXCEPTIONS);
  CHECK_EQ(set.buildPhase, "A0000000000000000000P002");
  CHECK_EQ(set.target, "");
  CHECK_EQ(join(set.membershipExceptions), "extra.txt");
  CHECK(set.publicHeaders.empty());
  CHECK(set.privateHeaders.empty());
  CHECK(set.additionalCompilerFlagsByRelativePath.empty());
  CHECK(set.attributesByRelativePath.empty());
  CHECK(set.platformFiltersByRelativePath.empty());
}

TEST("an exception set without optional fields") {
  project::Project p;
  std::string error;
  REQUIRE(parseSyncModel(p, error));

  const project::SyncExceptionSet &set =
      p.syncExceptionSets["A0000000000000000000E003"];
  CHECK(set.kind == project::SYNC_TARGET_EXCEPTIONS);
  CHECK_EQ(set.target, "A0000000000000000000T002");
  CHECK(set.membershipExceptions.empty());
  CHECK(set.publicHeaders.empty());
  CHECK(set.platformFiltersByRelativePath.empty());
  CHECK(p.objects.count("A0000000000000000000E003") == 1);
}

TEST("fields of the wrong type in a synchronized folder are ignored") {
  const std::string text = wrapObjects(
      "G = { isa = PBXFileSystemSynchronizedRootGroup; path = S;\n"
      "  explicitFileTypes = (a); explicitFolders = { a = b; };\n"
      "  exceptions = E; };\n"
      "E = { isa = PBXFileSystemSynchronizedBuildFileExceptionSet;\n"
      "  additionalCompilerFlagsByRelativePath = (x);\n"
      "  platformFiltersByRelativePath = { a.c = ios; b.c = { c = d; }; };\n"
      "  membershipExceptions = x.c; };\n");
  project::Project p;
  std::string error;
  REQUIRE(project::parseProject(text, "/tmp/T.xcodeproj", p, error));
  CHECK(p.warnings.empty());
  CHECK(p.fileReferences["G"].explicitFileTypes.empty());
  CHECK(p.fileReferences["G"].explicitFolders.empty());
  CHECK_EQ(join(p.fileReferences["G"].exceptions), "E");
  const project::SyncExceptionSet &set = p.syncExceptionSets["E"];
  CHECK(set.additionalCompilerFlagsByRelativePath.empty());
  CHECK_EQ(joinStringsMap(set.platformFiltersByRelativePath), "a.c=ios;b.c=");
  CHECK_EQ(join(set.membershipExceptions), "x.c");
}

// Apple's xcodebuild 27.3 ignores a single platformFilter = macos.
TEST("the single platformFilter of a target dependency") {
  const std::string text = wrapObjects(
      "A = { isa = PBXTargetDependency; platformFilter = ios; };\n"
      "B = { isa = PBXTargetDependency; platformFilter = maccatalyst; };\n"
      "C = { isa = PBXTargetDependency; platformFilter = macos; };\n"
      "D = { isa = PBXTargetDependency; platformFilters = (macos, ); };\n");
  project::Project p;
  std::string error;
  REQUIRE(project::parseProject(text, "/tmp/T.xcodeproj", p, error));
  CHECK_EQ(join(p.targetDependencies["A"].platformFilters), "ios");
  CHECK_EQ(join(p.targetDependencies["B"].platformFilters), "maccatalyst");
  CHECK(p.targetDependencies["C"].platformFilters.empty());
  CHECK_EQ(join(p.targetDependencies["D"].platformFilters), "macos");
}
