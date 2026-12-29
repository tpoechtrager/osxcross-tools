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

// String catalogs and app icons in a build (plan/resources.h). The files and
// the Info.plist keys are those of Xcode 27.3 for such a project.

#include <sys/stat.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult build(const std::string &dir,
                    const std::vector<std::string> &args) {
  return harness::runProgram(
      args, dir, {"PATH=" + harness::makeFakeToolchain() + ":/usr/bin:/bin"});
}

void replaceInFile(const std::string &file, const std::string &from,
                   const std::string &to) {
  std::string text;
  REQUIRE(ut::readFile(file, text));
  REQUIRE(text.find(from) != std::string::npos);
  text.replace(text.find(from), from.size(), to);
  REQUIRE(ut::writeFile(file, text));
}

// A PNG file as far as its size is read.
std::string png(unsigned pixels) {
  std::string out("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR", 16);

  for (int i = 0; i < 2; ++i) {
    for (int shift = 24; shift >= 0; shift -= 8)
      out += static_cast<char>((pixels >> shift) & 0xFF);
  }

  return out;
}

// The app project with a string catalog and an asset catalog with an icon.
std::string copyAppWithResources(const std::string &strings,
                                 const std::string &images) {
  const std::string dir = harness::copyProject("app");
  const std::string file = dir + "/app.xcodeproj/project.pbxproj";
  replaceInFile(file, "/* End PBXFileReference section */",
                "A1 = {isa = PBXFileReference; path = Text.xcstrings; "
                "lastKnownFileType = text.json.xcstrings; "
                "sourceTree = \"<group>\"; };\n"
                "A2 = {isa = PBXFileReference; path = Assets.xcassets; "
                "lastKnownFileType = folder.assetcatalog; "
                "sourceTree = \"<group>\"; };\n"
                "/* End PBXFileReference section */");
  replaceInFile(file, "/* End PBXBuildFile section */",
                "B1 = {isa = PBXBuildFile; fileRef = A1; };\n"
                "B2 = {isa = PBXBuildFile; fileRef = A2; };\n"
                "/* End PBXBuildFile section */");
  replaceInFile(file, "DD573F0E95DACD73A084A0A0,\n\t\t\t);",
                "DD573F0E95DACD73A084A0A0,\nB1,\nB2,\n\t\t\t);");
  replaceInFile(file, "97EB796A8315F8A57591A189,\n\t\t\t\tAE55",
                "97EB796A8315F8A57591A189,\nA1,\nA2,\n\t\t\t\tAE55");
  REQUIRE(ut::writeFile(dir + "/Text.xcstrings", strings));
  const std::string set = dir + "/Assets.xcassets/AppIcon.appiconset";
  REQUIRE(util::makeDirectories(set));
  REQUIRE(ut::writeFile(set + "/Contents.json",
                        "{\"images\": [" + images + "]}"));
  REQUIRE(ut::writeFile(set + "/a.png", png(32)));
  return dir;
}

const char *const Strings =
    "{\"sourceLanguage\": \"en\", \"version\": \"1.0\", \"strings\": {"
    "\"%lld files\": {\"localizations\": {\"de\": {\"variations\": "
    "{\"plural\": {\"other\": {\"stringUnit\": "
    "{\"value\": \"%lld Dateien\"}}}}}}},"
    "\"hello\": {\"extractionState\": \"manual\", \"localizations\": "
    "{\"de\": {\"stringUnit\": {\"value\": \"Hallo\"}}}}}}";

const char *const Image = "{\"idiom\": \"mac\", \"size\": \"16x16\", "
                          "\"scale\": \"2x\", \"filename\": \"a.png\"}";

plist::Value readPlist(const std::string &path) {
  std::string text;
  REQUIRE(ut::readFile(path, text));
  plist::Value value;
  REQUIRE(plist::parse(text, value));
  return value;
}

} // unnamed namespace

TEST("a string catalog and an app icon") {
  const std::string dir = copyAppWithResources(Strings, Image);
  const std::vector<std::string> args = {
      "-alltargets", "STRINGS_FILE_OUTPUT_ENCODING=UTF-8"};
  ut::RunResult result = build(dir, args);
  CHECK_EQ(result.exitCode, 0);
  const std::string resources =
      dir + "/build/Release/app.app/Contents/Resources";
  CHECK_EQ(readPlist(resources + "/de.lproj/Text.strings")["hello"].string,
           "Hallo");
  CHECK_EQ(readPlist(resources + "/en.lproj/Text.strings")["hello"].string,
           "hello");
  CHECK(readPlist(resources + "/de.lproj/Text.stringsdict")["%lld files"]
            .isDict());
  CHECK(!util::pathExists(resources + "/en.lproj/Text.stringsdict"));
  CHECK(!util::pathExists(resources + "/Text.xcstrings"));

  std::string icns;
  REQUIRE(ut::readFile(resources + "/AppIcon.icns", icns));
  CHECK_EQ(icns.substr(0, 4), "icns");
  CHECK_EQ(icns.substr(8, 4), "ic11");
  const plist::Value info =
      readPlist(dir + "/build/Release/app.app/Contents/Info.plist");
  CHECK_EQ(info["CFBundleIconFile"].string, "AppIcon");
  CHECK_EQ(info["CFBundleIconName"].string, "AppIcon");
  CHECK_CONTAINS(result.out, "Assets.xcassets: folder.assetcatalog is not "
                             "compiled, only the app icon 'AppIcon' is taken "
                             "from it, and it is copied as it is");
  CHECK_NOT_CONTAINS(result.out, "text.json.xcstrings");

  result = build(dir, args);
  CHECK_EQ(result.exitCode, 0);
  CHECK_NOT_CONTAINS(result.out, "CompileXCStrings ");
  CHECK_NOT_CONTAINS(result.out, "CompileAssetCatalog ");
}

TEST("a build rule replaces the steps for string and asset catalogs") {
  const std::string dir = copyAppWithResources(Strings, Image);
  const std::string file = dir + "/app.xcodeproj/project.pbxproj";
  std::string rules = "/* Begin PBXBuildRule section */\n";

  for (const char *type : {"text.json.xcstrings", "folder.assetcatalog"})
    rules += std::string(type[0] == 't' ? "C1" : "C2") +
             " = {isa = PBXBuildRule; fileType = " + type +
             "; compilerSpec = com.apple.compilers.proxy.script; "
             "outputFiles = (\"$(TARGET_TEMP_DIR)/$(INPUT_FILE_BASE).rule\"); "
             "runOncePerArchitecture = 0; "
             "script = \"echo rule > \\\"$SCRIPT_OUTPUT_FILE_0\\\"\"; };\n";

  replaceInFile(file, "/* Begin PBXBuildFile section */",
                rules + "/* End PBXBuildRule section */\n"
                        "/* Begin PBXBuildFile section */");
  replaceInFile(file, "buildRules = (", "buildRules = (C1, C2,");
  const ut::RunResult result = build(dir, {"-alltargets"});
  CHECK_EQ(result.exitCode, 0);
  const std::string temp = dir + "/build/app.build/Release/app.build/";
  CHECK_CONTAINS(result.out, "RuleScriptExecution " + temp + "Text.rule ");
  CHECK_CONTAINS(result.out, "RuleScriptExecution " + temp + "Assets.rule ");
  CHECK_NOT_CONTAINS(result.out, "CompileXCStrings ");
  CHECK_NOT_CONTAINS(result.out, "CompileAssetCatalog ");
  CHECK_NOT_CONTAINS(result.out, "is not compiled");
  const std::string contents = dir + "/build/Release/app.app/Contents";
  CHECK(!util::pathExists(contents + "/Resources/de.lproj/Text.strings"));
  CHECK(!util::pathExists(contents + "/Resources/Assets.xcassets"));
  CHECK_EQ(readPlist(contents + "/Info.plist")["CFBundleIconName"].string, "");
}

TEST("an icon image with the wrong size") {
  const std::string dir = copyAppWithResources(
      Strings, "{\"idiom\": \"mac\", \"size\": \"128x128\", "
               "\"filename\": \"a.png\"}");
  const ut::RunResult result = build(dir, {"-alltargets"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "a.png: warning: the image is 32x32 pixels, not "
                             "128x128, left out of the app icon");
  CHECK_CONTAINS(result.out, "the app icon set has no image for this "
                             "platform");
  CHECK_NOT_CONTAINS(result.out, "CompileAssetCatalog ");
}

TEST("a string catalog that is not valid stops the build") {
  const std::string dir = copyAppWithResources("{\"strings\": {}}", Image);
  const ut::RunResult result = build(dir, {"-alltargets"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "Text.xcstrings: Missing required key 'sourceLanguage'");
  CHECK_NOT_CONTAINS(result.out, "CompileC");
}

namespace {

// An actool that writes Assets.car and a partial Info.plist, and says that it
// left something out. 'version' goes into the answer to --version, 'more' is
// run with its output directory in $out.
std::string writeAssetCompiler(const std::string &version,
                               const std::string &more = std::string()) {
  const std::string path = ut::tmpDir() + "/actool";
  REQUIRE(ut::writeFile(
      path, "#!/bin/sh\n"
            "if [ \"$1\" = --version ]; then echo '" + version + "'; exit; fi\n"
            "out= plist= symbols=\n"
            "while [ $# -gt 0 ]; do\n"
            "  case $1 in\n"
            "    --compile) out=$2; shift ;;\n"
            "    --output-partial-info-plist) plist=$2; shift ;;\n"
            "    --generate-*-symbols|--generate-asset-symbol-index)\n"
            "      echo \"$1\" > \"$2\"; symbols=1; shift ;;\n"
            "  esac\n"
            "  shift\n"
            "done\n"
            "[ -z \"$symbols\" ] || exit 0\n"
            "echo car > \"$out/Assets.car\"\n" + more + "\n"
            "echo '<?xml version=\"1.0\"?><plist version=\"1.0\"><dict>"
            "<key>CFBundleIconName</key><string>FromActool</string>"
            "</dict></plist>' > \"$plist\"\n"
            "echo '/x.xcassets: warning: Left out: a thing.'\n"
            "echo 'actool: warning: 1 item was left out.'\n"));
  REQUIRE(chmod(path.c_str(), 0755) == 0);
  return path;
}

ut::RunResult buildWithActool(const std::string &dir, const std::string &actool,
                              std::vector<std::string> args = {
                                  "-alltargets"}) {
  return harness::runProgram(
      args, dir,
      {"PATH=" + harness::makeFakeToolchain() + ":/usr/bin:/bin",
       "ACTOOL=" + actool});
}

} // unnamed namespace

TEST("asset catalogs are compiled by actool") {
  const std::string dir = copyAppWithResources(Strings, Image);
  const std::string actool =
      writeAssetCompiler("<key>osxcross-version</key>");
  ut::RunResult result = buildWithActool(dir, actool);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "CompileAssetCatalog ");
  CHECK_CONTAINS(result.out, "--platform macosx --target-device mac ");
  CHECK_CONTAINS(result.out, " --skip-unsupported");
  CHECK_NOT_CONTAINS(result.out, "folder.assetcatalog is not");
  const std::string app = dir + "/build/Release/app.app/Contents";
  CHECK(ut::pathExists(app + "/Resources/Assets.car"));
  CHECK(!ut::pathExists(app + "/Resources/Assets.xcassets"));
  const plist::Value info = readPlist(app + "/Info.plist");
  CHECK_EQ(info["CFBundleIconName"].string, "FromActool");

  // The step does not run again, and what was left out is named again.
  result = buildWithActool(dir, actool);
  CHECK_EQ(result.exitCode, 0);
  CHECK_NOT_CONTAINS(result.out, "CompileAssetCatalog ");
  CHECK_CONTAINS(result.out, "Left out: a thing.\n");
  CHECK_CONTAINS(result.out, "1 item was left out.\n");

  // A new file in a catalog is an input.
  REQUIRE(ut::writeFile(dir + "/Assets.xcassets/new", "x"));
  result = buildWithActool(dir, actool);
  CHECK_CONTAINS(result.out, "CompileAssetCatalog ");

  // A file of actool that is gone is made again.
  REQUIRE(unlink((app + "/Resources/Assets.car").c_str()) == 0);
  result = buildWithActool(dir, actool);
  CHECK(ut::pathExists(app + "/Resources/Assets.car"));
}

TEST("actool is strict when the setting or the program says so") {
  const std::string dir = copyAppWithResources(Strings, Image);
  ut::RunResult result = buildWithActool(
      dir, writeAssetCompiler("<key>osxcross-version</key>"),
      {"-alltargets",
       "OSXCROSS_TOOLS_XC_PROJECT_BUILD_STRICT_ASSET_CATALOGS=YES"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_NOT_CONTAINS(result.out, "--skip-unsupported");

  // Apple's does not have the option.
  result = buildWithActool(dir, writeAssetCompiler("Apple"));
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "CompileAssetCatalog ");
  CHECK_NOT_CONTAINS(result.out, "--skip-unsupported");

  result = buildWithActool(dir, ut::tmpDir() + "/missing");
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err, "is not a program that can run");
}

namespace {

// Adds a script phase before or after the Resources phase of the app.
void addScript(const std::string &dir, const std::string &id,
               const std::string &script, bool before) {
  const std::string file = dir + "/app.xcodeproj/project.pbxproj";
  replaceInFile(file, "/* Begin PBXSourcesBuildPhase section */",
                id + " = {isa = PBXShellScriptBuildPhase; files = (); "
                     "inputPaths = (); outputPaths = (); shellPath = /bin/sh; "
                     "shellScript = \"" + script + "\"; };\n"
                     "/* Begin PBXSourcesBuildPhase section */");
  const std::string resources = "87324E4A3C44983F20860A39,";
  replaceInFile(file, resources,
                before ? id + ",\n" + resources : resources + "\n" + id + ",");
}

// Adds a file to the Resources phase of the app.
void addResource(const std::string &dir, const std::string &name) {
  const std::string file = dir + "/app.xcodeproj/project.pbxproj";
  replaceInFile(file, "/* End PBXFileReference section */",
                "A3 = {isa = PBXFileReference; path = " + name +
                    "; sourceTree = \"<group>\"; };\n"
                    "/* End PBXFileReference section */");
  replaceInFile(file, "/* End PBXBuildFile section */",
                "B3 = {isa = PBXBuildFile; fileRef = A3; };\n"
                "/* End PBXBuildFile section */");
  replaceInFile(file, "B2,\n", "B2,\nB3,\n");
}

const char *const Ours = "<key>osxcross-version</key>";

} // unnamed namespace

TEST("scripts around the Resources phase and actool") {
  const std::string dir = copyAppWithResources(Strings, Image);
  // The first one writes into the catalog, the second one reads what actool
  // wrote.
  addScript(dir, "C1",
            "if [ -f again ]; then echo new > Assets.xcassets/new; fi", true);
  addScript(dir, "C2",
            "test -f \\\"$TARGET_BUILD_DIR/$UNLOCALIZED_RESOURCES_FOLDER_PATH"
            "/Assets.car\\\"",
            false);
  const std::string actool = writeAssetCompiler(Ours);
  ut::RunResult result = buildWithActool(dir, actool);
  CHECK_EQ(result.exitCode, 0);

  // The catalog is as the script left it in the same build.
  REQUIRE(ut::writeFile(dir + "/again", ""));
  result = buildWithActool(dir, actool);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "CompileAssetCatalog ");
}

TEST("a script creates an asset catalog") {
  const std::string dir = copyAppWithResources(Strings, Image);
  REQUIRE(rename((dir + "/Assets.xcassets").c_str(),
                 (dir + "/Source").c_str()) == 0);
  addScript(dir, "C1", "cp -R Source Assets.xcassets", true);
  const ut::RunResult result =
      buildWithActool(dir, writeAssetCompiler(Ours));
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "CompileAssetCatalog ");
}

TEST("a script before the sources makes a catalog for the asset symbols") {
  const std::string dir = copyAppWithResources(Strings, Image);
  REQUIRE(rename((dir + "/Assets.xcassets").c_str(),
                 (dir + "/Source").c_str()) == 0);
  addScript(dir, "C1", "cp -R Source Assets.xcassets", true);
  // Before Compile Sources instead of before Copy Bundle Resources.
  const std::string file = dir + "/app.xcodeproj/project.pbxproj";
  replaceInFile(file, "C1,\n", "");
  replaceInFile(file, "E49E6DFE651CE410CD9D406C,",
                "C1,\nE49E6DFE651CE410CD9D406C,");
  const ut::RunResult result =
      buildWithActool(dir, writeAssetCompiler(Ours));
  CHECK_EQ(result.exitCode, 0);
  const size_t symbols = result.out.find("GenerateAssetSymbols ");
  CHECK(result.out.find("PhaseScriptExecution ") < symbols);
  CHECK(symbols < result.out.find("CompileC "));
}

TEST("a file of actool that another step makes now is left alone") {
  const std::string dir = copyAppWithResources(Strings, Image);
  buildWithActool(dir, writeAssetCompiler(
                           Ours, "echo old > \"$out/AppIcon.icns\""));
  const std::string icon =
      dir + "/build/Release/app.app/Contents/Resources/AppIcon.icns";
  CHECK(ut::pathExists(icon));

  // The project copies the file itself now.
  addResource(dir, "AppIcon.icns");
  REQUIRE(ut::writeFile(dir + "/AppIcon.icns", "manual"));
  REQUIRE(ut::writeFile(dir + "/Assets.xcassets/new", ""));
  ut::RunResult result = buildWithActool(dir, writeAssetCompiler(Ours));
  CHECK_EQ(result.exitCode, 0);
  std::string content;
  REQUIRE(ut::readFile(icon, content));
  CHECK_EQ(content, "manual");

  // actool still writes it.
  result = buildWithActool(
      dir, writeAssetCompiler(Ours, "echo actool > \"$out/AppIcon.icns\""));
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err, "Multiple commands produce");
}

TEST("a file of actool that a copy makes is found without a changed catalog") {
  const std::string dir = copyAppWithResources(Strings, Image);
  const std::string actool =
      writeAssetCompiler(Ours, "echo actool > \"$out/AppIcon.icns\"");
  CHECK_EQ(buildWithActool(dir, actool).exitCode, 0);

  addResource(dir, "AppIcon.icns");
  REQUIRE(ut::writeFile(dir + "/AppIcon.icns", "manual"));
  const ut::RunResult result = buildWithActool(dir, actool);
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err, "Multiple commands produce");
}

TEST("another selected Xcode makes actool run again") {
  const std::string dir = copyAppWithResources(Strings, Image);
  const std::string actool = writeAssetCompiler(Ours);
  const std::string bin = ut::tmpDir() + "/select";
  REQUIRE(util::makeDirectories(bin));
  const auto select = [&](const std::string &developerDir) {
    REQUIRE(ut::writeFile(bin + "/xcode-select",
                          "#!/bin/sh\necho " + developerDir + "\n"));
    REQUIRE(chmod((bin + "/xcode-select").c_str(), 0755) == 0);
    return harness::runProgram(
        {"-alltargets"}, dir,
        {"PATH=" + bin + ":" + harness::makeFakeToolchain() +
             ":/usr/bin:/bin",
         "ACTOOL=" + actool});
  };
  CHECK_CONTAINS(select("/a").out, "CompileAssetCatalog ");
  CHECK_NOT_CONTAINS(select("/a").out, "CompileAssetCatalog ");
  CHECK_CONTAINS(select("/b").out, "CompileAssetCatalog ");
}

TEST("a build rule without a script and actool") {
  const std::string dir = copyAppWithResources(Strings, Image);
  const std::string file = dir + "/app.xcodeproj/project.pbxproj";
  replaceInFile(file, "/* Begin PBXBuildFile section */",
                "/* Begin PBXBuildRule section */\n"
                "C2 = {isa = PBXBuildRule; fileType = folder.assetcatalog; "
                "compilerSpec = com.apple.compilers.assetcatalog; "
                "isEditable = 1; outputFiles = (); };\n"
                "/* End PBXBuildRule section */\n"
                "/* Begin PBXBuildFile section */");
  replaceInFile(file, "buildRules = (", "buildRules = (C2,");
  const ut::RunResult result =
      buildWithActool(dir, writeAssetCompiler(Ours));
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Assets.xcassets is compiled as without it, ");
  CHECK_CONTAINS(result.out, "CompileAssetCatalog ");
}

TEST("actool gets the settings of the asset catalog compiler") {
  const std::string dir = copyAppWithResources(Strings, Image);
  const std::string actool =
      writeAssetCompiler("<key>osxcross-version</key>");
  const ut::RunResult result = buildWithActool(
      dir, actool,
      {"-alltargets",
       "ASSETCATALOG_COMPILER_ALTERNATE_APPICON_NAMES=\"Night Mode\" Day",
       "ASSETCATALOG_COMPILER_INCLUDE_ALL_APPICON_ASSETS=YES",
       "ASSETCATALOG_COMPILER_INCLUDE_INFOPLIST_LOCALIZATIONS=NO",
       "ASSETCATALOG_COMPILER_COMPRESS_PNGS=YES",
       "ASSETCATALOG_OTHER_FLAGS=--errors"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "--include-all-app-icons --alternate-app-icon ");
  CHECK_CONTAINS(result.out, "Night\\ Mode --alternate-app-icon Day");
  CHECK_CONTAINS(result.out, "--compress-pngs");
  CHECK_CONTAINS(result.out,
                 "--include-partial-info-plist-localizations NO");
  CHECK_CONTAINS(result.out, "--development-region en");
  CHECK_CONTAINS(result.out, "--errors");
}

TEST("actool gets the devices and the deployment target of iOS") {
  const std::string dir = copyAppWithResources(Strings, Image);
  const ut::RunResult result = buildWithActool(
      dir, writeAssetCompiler("<key>osxcross-version</key>"),
      {"-alltargets", "-sdk", "iphoneos", "ARCHS=arm64",
       "CODE_SIGNING_ALLOWED=NO", "TARGETED_DEVICE_FAMILY=1,2",
       "IPHONEOS_DEPLOYMENT_TARGET=15.0"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "--platform iphoneos --target-device iphone "
                             "--target-device ipad "
                             "--minimum-deployment-target 15.0 ");
}

TEST("the asset symbols are generated before the sources are compiled") {
  const std::string dir = copyAppWithResources(Strings, Image);
  const std::string actool = writeAssetCompiler(Ours);
  ut::RunResult result = buildWithActool(dir, actool);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "GenerateAssetSymbols ");
  CHECK_CONTAINS(result.out, "--bundle-identifier org.example.app ");
  // Without Swift sources only the header and the index are asked for.
  CHECK_CONTAINS(result.out, "--generate-objc-asset-symbols ");
  CHECK_NOT_CONTAINS(result.out, "--generate-swift-asset-symbols");
  CHECK(result.out.find("GenerateAssetSymbols ") <
        result.out.find("CompileC "));

  result = buildWithActool(dir, actool);
  CHECK_EQ(result.exitCode, 0);
  CHECK_NOT_CONTAINS(result.out, "GenerateAssetSymbols ");

  const std::string header =
      dir + "/build/app.build/Release/app.build/DerivedSources/"
            "GeneratedAssetSymbols.h";
  CHECK(ut::pathExists(header));

  result = buildWithActool(
      dir, actool,
      {"-alltargets", "ASSETCATALOG_COMPILER_GENERATE_ASSET_SYMBOLS=NO"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_NOT_CONTAINS(result.out, "GenerateAssetSymbols ");
  // As after a clean build, no source can include it.
  CHECK(!ut::pathExists(header));
}
