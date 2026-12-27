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

// Interface files that an installed ibtool compiles (docs/external-tools.md).
// A stand-in of the tests takes its place; no Xcode is needed.

#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const char *const AllTools =
    "OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=YES";

// Logs its arguments to $STANDIN_LOG and writes what Apple's ibtool writes,
// as far as xc-project-build looks at it. $STANDIN_MODE makes it fail:
//   fail       writes a part and exits with 1
//   missing    writes nothing
//   empty      writes empty files
//   magic      writes files that are not NIB files
//   link       writes a symbolic link instead of a file
//   outside    writes to $STANDIN_OUTSIDE instead
//   kill       writes a part, stops xc-project-build and waits
//   nostrings  leaves out the localized strings
//   nibdir     writes a XIB as a folder with two NIB files
//   linkdir    makes the folder of the strings a link to another one
//   linkparent makes the folder of the XIB output a link to another one
//   flat       writes a XIB as --flatten NO does
// It adds its PATH to $STANDIN_LOG.path.
// $STANDIN_PLIST is the content of the partial Info.plist.
const char *const StandIn = R"SH(#!/bin/sh
echo "$0 $*" >> "$STANDIN_LOG"
echo "$PATH" >> "$STANDIN_LOG.path"
compile=; dir=; link=; partial=; companions=; src=; linked=
while [ $# -gt 0 ]; do
  case $1 in
  --compile) compile=$2; shift ;;
  --compilation-directory) dir=$2; shift ;;
  --link) link=$2; shift ;;
  --output-partial-info-plist) partial=$2; shift ;;
  --companion-strings-file) companions="$companions $2"; shift ;;
  --flatten|--module|--target-device) shift ;;
  --minimum-deployment-target|--platform) shift ;;
  --output-format) shift ;;
  --*) ;;
  *) if [ -n "$link" ]; then linked="$linked $1"; else src=$1; fi ;;
  esac
  shift
done
mode=$STANDIN_MODE
[ "$mode" = outside ] && { compile=$STANDIN_OUTSIDE; dir=; link=; }
content() {
  case $mode in
  empty) : > "$1" ;;
  magic) echo text > "$1" ;;
  link) ln -sf /etc/hosts "$1" ;;
  *) echo "NIBArchive $src" > "$1" ;;
  esac
}
dictionary() {
  printf '<?xml version="1.0"?><plist version="1.0"><dict>%s</dict></plist>\n' \
    "$1" > "$2"
}
[ "$mode" = missing ] && exit 0
if [ -n "$link" ]; then
  for compiled in $linked; do
    lproj=${compiled%/*}; lproj=${lproj##*/}
    case $lproj in *.lproj) out=$link/$lproj ;; *) out=$link ;; esac
    mkdir -p "$out"
    name=${compiled##*/}
    cp -R "$compiled" "$out/$name"
    if [ -f "$compiled/StringsFiles.plist" ]; then
      rm "${out:?}/${name:?}/StringsFiles.plist"
      while IFS='|' read -r language file; do
        [ "$mode" = nostrings ] && continue
        mkdir -p "$link/$language.lproj"
        cp "$file" "$link/$language.lproj/${name%.storyboardc}.strings"
      done < "$compiled/StringsFiles.plist"
    fi
  done
elif [ -n "$dir" ]; then
  name=${src##*/}; name=${name%.storyboard}
  out=$dir/$name.storyboardc
  mkdir -p "$out"
  content "$out/main.nib"
  [ "$mode" = fail ] && { echo "$src: error: stand-in failure"; exit 1; }
  dictionary "<key>UIStoryboardVersion</key><integer>1</integer>" \
    "$out/Info.plist"
  for companion in $companions; do
    echo "${companion%%:*}|${companion#*:}" >> "$out/StringsFiles.plist"
  done
elif [ -n "$compile" ]; then
  if [ "$mode" = linkparent ]; then
    mkdir -p "$STANDIN_OUTSIDE.nib"
    rmdir "${compile%/*}"
    ln -s "$STANDIN_OUTSIDE.nib" "${compile%/*}"
  fi
  if [ "$mode" = flat ]; then
    mkdir -p "$compile"
    echo '<?xml version="1.0"?>' > "$compile/designable.nib"
    content "$compile/keyedobjects.nib"
  elif [ "$mode" = nibdir ]; then
    mkdir -p "$compile"
    content "$compile/keyedobjects.nib"
    content "$compile/keyedobjects-101300.nib"
  else
    content "$compile"
  fi
  [ "$mode" = fail ] && { echo "$src: error: stand-in failure"; exit 1; }
  [ "$mode" = kill ] && { kill -9 "$PPID"; sleep 1; exit 1; }
  name=${compile##*/}; name=${name%.nib}
  for companion in $companions; do
    [ "$mode" = nostrings ] && continue
    out=${compile%/*}; out=${out%/*}/${companion%%:*}.lproj
    if [ "$mode" = linkdir ]; then
      mkdir -p "$STANDIN_OUTSIDE.strings"
      ln -s "$STANDIN_OUTSIDE.strings" "$out"
    fi
    mkdir -p "$out"
    cp "${companion#*:}" "$out/$name.strings"
  done
fi
[ -n "$partial" ] && dictionary "$STANDIN_PLIST" "$partial"
exit 0
)SH";

void replaceInFile(const std::string &file, const std::string &from,
                   const std::string &to) {
  std::string text;
  REQUIRE(ut::readFile(file, text));
  REQUIRE(text.find(from) != std::string::npos);
  text.replace(text.find(from), from.size(), to);
  REQUIRE(ut::writeFile(file, text));
}

// The app project with the files that a test adds.
struct Project {
  std::string dir;
  std::string pbxproj;
  std::string tools; // the directory of the stand-in
  std::string bin;   // of the fake toolchain
  std::string log;   // of the stand-in
  std::string resources;
  int ids = 0;

  Project() {
    dir = harness::copyProject("app");
    pbxproj = dir + "/app.xcodeproj/project.pbxproj";
    bin = harness::makeFakeToolchain();
    tools = ut::tmpDir() + "/tools";
    log = ut::tmpDir() + "/standin.log";
    resources = dir + "/build/Release/app.app/Contents/Resources";
    REQUIRE(util::makeDirectories(tools));
    REQUIRE(ut::writeFile(tools + "/ibtool", StandIn, 0755));
  }

  // Writes a file and adds a reference to it; returns the id.
  std::string addReference(const std::string &path) {
    const std::string id = "F" + std::to_string(++ids);
    REQUIRE(util::makeDirectories(util::getDirName(dir + "/" + path)));
    REQUIRE(ut::writeFile(dir + "/" + path, "\"" + path + "\" = \"x\";\n"));
    const std::string type =
        util::endsWith(path, ".strings") ? "text.plist.strings"
        : util::endsWith(path, ".xib")   ? "file.xib"
                                         : "file.storyboard";
    replaceInFile(pbxproj, "/* End PBXFileReference section */",
                  id + " = {isa = PBXFileReference; path = \"" + path +
                      "\"; lastKnownFileType = " + type +
                      "; sourceTree = SOURCE_ROOT; };\n"
                      "/* End PBXFileReference section */");
    return id;
  }

  // Adds a build file of the reference to the Resources phase.
  void addBuildFile(const std::string &reference) {
    replaceInFile(pbxproj, "/* End PBXBuildFile section */",
                  "B" + reference + " = {isa = PBXBuildFile; fileRef = " +
                      reference + "; };\n/* End PBXBuildFile section */");
    const std::string first = "files = (\n\t\t\t\tEDD30D281515CA5DE250F621,";
    replaceInFile(pbxproj, first, first + "\nB" + reference + ",");
  }

  void addFile(const std::string &path) { addBuildFile(addReference(path)); }

  // A localized group of the files.
  void addGroup(const std::string &name,
                const std::vector<std::string> &paths) {
    std::string children;

    for (const std::string &path : paths)
      children += addReference(path) + ", ";

    const std::string id = "G" + std::to_string(++ids);
    replaceInFile(pbxproj, "/* End PBXVariantGroup section */",
                  id + " = {isa = PBXVariantGroup; children = (" + children +
                      "); name = " + name + "; sourceTree = \"<group>\"; };\n"
                      "/* End PBXVariantGroup section */");
    addBuildFile(id);
  }

  // Win.xib and Main.storyboard in Base.lproj with German strings.
  void addInterfaces() {
    addGroup("Win.xib", {"Base.lproj/Win.xib", "de.lproj/Win.strings"});
    addGroup("Main.storyboard",
             {"Base.lproj/Main.storyboard", "de.lproj/Main.strings"});
  }

  std::vector<std::string> environment(const std::string &mode = "") const {
    return {"PATH=" + tools + ":" + bin + ":/usr/bin:/bin",
            "OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=",
            "STANDIN_LOG=" + log, "STANDIN_MODE=" + mode};
  }

  ut::RunResult build(std::vector<std::string> args = {AllTools},
                      const std::string &mode = "",
                      const std::vector<std::string> &more = {}) const {
    args.insert(args.begin(), "-alltargets");
    std::vector<std::string> env = environment(mode);
    env.insert(env.end(), more.begin(), more.end());
    return harness::runProgram(args, dir, env);
  }

  std::string calls() const {
    std::string text;
    ut::readFile(log, text);
    return text;
  }

  bool has(const std::string &name) const {
    return util::pathExists(resources + "/" + name);
  }
};

size_t count(const std::string &text, const std::string &part) {
  size_t found = 0;

  for (size_t pos = text.find(part); pos != std::string::npos;
       pos = text.find(part, pos + 1))
    ++found;

  return found;
}

plist::Value readInfoPlist(const Project &project) {
  std::string text;
  REQUIRE(ut::readFile(project.resources + "/../Info.plist", text));
  plist::Value value;
  REQUIRE(plist::parse(text, value));
  return value;
}

void checkNothingPublished(const Project &project) {
  CHECK(!project.has("Base.lproj/Win.nib"));
  CHECK(!project.has("Base.lproj/Main.storyboardc"));
  CHECK(!project.has("de.lproj/Win.strings"));
  CHECK(!project.has("de.lproj/Main.strings"));
}

// Tests that expect no ibtool keep /usr/bin in PATH for the shell's tools,
// where macOS has one.
void skipWithSystemIbtool() {
  if (util::pathExists("/usr/bin/ibtool"))
    SKIP("/usr/bin has an ibtool");
}

} // unnamed namespace

TEST("interface files are copied unless a program is asked for") {
  Project project;
  project.addInterfaces();
  const ut::RunResult result = project.build({});
  CHECK_EQ(result.exitCode, 0);
  CHECK(project.calls().empty());
  CHECK(project.has("Base.lproj/Win.xib"));
  CHECK(project.has("Base.lproj/Main.storyboard"));
  CHECK_CONTAINS(result.out,
                 "file.xib is not compiled, it is copied as it is; to compile "
                 "it with '" + project.tools +
                     "/ibtool', set IBC_EXEC or "
                     "OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=YES");
  CHECK_NOT_CONTAINS(harness::readToolLog("xcrun-find"), "xcrun-find");
}

TEST("interface files are compiled, linked and merged into Info.plist") {
  Project project;
  project.addInterfaces();
  const ut::RunResult result = project.build(
      {AllTools}, "",
      {"STANDIN_PLIST=<key>UIAppFonts</key><array><string>A.ttf</string>"
       "</array>"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(project.has("Base.lproj/Win.nib"));
  CHECK(project.has("Base.lproj/Main.storyboardc/Info.plist"));
  CHECK(project.has("Base.lproj/Main.storyboardc/main.nib"));
  CHECK(!project.has("Base.lproj/Main.storyboardc/StringsFiles.plist"));
  CHECK(!project.has("Base.lproj/Win.xib"));
  CHECK(!project.has("Base.lproj/Main.storyboard"));
  std::string strings;
  REQUIRE(ut::readFile(project.resources + "/de.lproj/Win.strings", strings));
  CHECK_EQ(strings, "\"de.lproj/Win.strings\" = \"x\";\n");
  REQUIRE(ut::readFile(project.resources + "/de.lproj/Main.strings", strings));
  CHECK_EQ(strings, "\"de.lproj/Main.strings\" = \"x\";\n");
  CHECK_EQ(readInfoPlist(project)["UIAppFonts"][0].string, "A.ttf");
  CHECK_CONTAINS(result.out,
                 "warning: using the external program '" + project.tools +
                     "/ibtool' for 2 files; xc-project-build checks only that "
                     "its outputs exist and have the expected type (in target "
                     "'app' from project 'app')");
  CHECK_NOT_CONTAINS(result.out, "is not compiled");
  CHECK_NOT_CONTAINS(result.out, "are not passed to");

  // The calls, as Xcode 27.3 makes them.
  const std::string calls = project.calls();
  CHECK_EQ(count(calls, "\n"), 3u);
  const std::string options = " --errors --warnings --notices --module app";
  const std::string rest = " --auto-activate-custom-fonts --target-device mac "
                           "--minimum-deployment-target 11.0 --output-format "
                           "human-readable-text";
  CHECK_CONTAINS(calls, project.tools + "/ibtool" + options +
                            " --output-partial-info-plist ");
  CHECK_CONTAINS(calls, "PartialInfo.plist" + rest +
                            " --companion-strings-file de:" + project.dir +
                            "/de.lproj/Win.strings --compile ");
  CHECK_CONTAINS(calls, "/out/Base.lproj/Win.nib " + project.dir +
                            "/Base.lproj/Win.xib");
  CHECK_CONTAINS(calls, " --companion-strings-file de:" + project.dir +
                            "/de.lproj/Main.strings " + project.dir +
                            "/Base.lproj/Main.storyboard "
                            "--compilation-directory ");
  CHECK_CONTAINS(calls,
                 options + " --target-device mac --minimum-deployment-target "
                           "11.0 --output-format human-readable-text --link ");

  // Nothing changed.
  CHECK_EQ(project.build().exitCode, 0);
  CHECK_EQ(count(project.calls(), "\n"), 3u);
  // A removed product is made again.
  REQUIRE(platform::removeFile(project.resources +
                               "/Base.lproj/Main.storyboardc/main.nib"));
  CHECK_EQ(project.build().exitCode, 0);
  CHECK_EQ(count(project.calls(), "\n"), 4u);
  CHECK(project.has("Base.lproj/Main.storyboardc/main.nib"));
  // Changed strings compile their file and link again.
  REQUIRE(ut::writeFile(project.dir + "/de.lproj/Main.strings", "new\n"));
  CHECK_EQ(project.build().exitCode, 0);
  CHECK_EQ(count(project.calls(), "\n"), 6u);
  REQUIRE(ut::readFile(project.resources + "/de.lproj/Main.strings", strings));
  CHECK_EQ(strings, "new\n");
  // Another program runs for all files.
  REQUIRE(ut::writeFile(project.tools + "/ibtool",
                        std::string(StandIn) + "\n", 0755));
  CHECK_EQ(project.build().exitCode, 0);
  CHECK_EQ(count(project.calls(), "\n"), 9u);
}

TEST("removed interface files and languages leave nothing behind") {
  Project project;
  project.addInterfaces();
  project.addFile("Other.storyboard");
  CHECK_EQ(project.build().exitCode, 0);
  CHECK(project.has("Other.storyboardc/Info.plist"));

  // Without German strings for the XIB and without the second storyboard.
  replaceInFile(project.pbxproj, "F1, F2, ", "F1, ");
  replaceInFile(project.pbxproj, "BF7,\n", "");
  CHECK_EQ(project.build().exitCode, 0);
  CHECK(!project.has("de.lproj/Win.strings"));
  CHECK(!project.has("Other.storyboardc"));
  CHECK(project.has("de.lproj/Main.strings"));

  // A build that fails before it gets to the steps of the program does not
  // forget what they published.
  REQUIRE(ut::writeFile(project.dir + "/main.m", "changed\n"));
  CHECK_EQ(project.build({AllTools, "-jobs", "1"}, "", {"FAKE_FAIL=main.m"})
               .exitCode,
           65);
  REQUIRE(ut::writeFile(project.dir + "/main.m", "int main() {}\n"));

  // Without a program, the sources are copied again and the compiled files
  // go.
  CHECK_EQ(project.build({}).exitCode, 0);
  CHECK(project.has("Base.lproj/Win.xib"));
  CHECK(project.has("Base.lproj/Main.storyboard"));
  CHECK(!project.has("Base.lproj/Win.nib"));
  CHECK(!project.has("Base.lproj/Main.storyboardc"));

  // And the copies go with the program.
  CHECK_EQ(project.build().exitCode, 0);
  CHECK(project.has("Base.lproj/Main.storyboardc/main.nib"));
  CHECK(!project.has("Base.lproj/Win.xib"));
  CHECK(!project.has("Base.lproj/Main.storyboard"));
}

TEST("a failed or wrong run of the program publishes nothing") {
  Project project;
  project.addInterfaces();

  for (const std::string mode : {"fail", "missing", "empty", "magic", "link",
                                 "outside", "nostrings", "linkdir",
                                 "linkparent"}) {
    const ut::RunResult result = project.build(
        {AllTools, "-jobs", "1"}, mode,
        {"STANDIN_OUTSIDE=" + ut::tmpDir() + "/elsewhere"});
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.err, "** BUILD FAILED **");

    if (mode == "fail")
      CHECK_CONTAINS(result.out, "stand-in failure");
    else if (mode == "magic")
      CHECK_CONTAINS(result.out, "which is not a NIB file");
    else if (mode == "linkparent")
      CHECK_CONTAINS(result.out, "through a link");
    else if (mode != "link")
      CHECK_CONTAINS(result.out, "did not write");

    // These modes change only the XIB, so that the storyboard is compiled and
    // linked.
    if (mode == "linkdir" || mode == "linkparent") {
      CHECK(!project.has("Base.lproj/Win.nib"));
      CHECK(!project.has("de.lproj/Win.strings"));
      continue;
    }

    checkNothingPublished(project);
    // Missing strings of a storyboard show only at the link.
    if (mode != "nostrings")
      CHECK_NOT_CONTAINS(result.out, "\nLinkStoryboards ");

  }

  CHECK_EQ(project.build().exitCode, 0);
  CHECK(project.has("Base.lproj/Win.nib"));
  CHECK(project.has("Base.lproj/Main.storyboardc/main.nib"));

  // A failure after a good build leaves no old product either.
  REQUIRE(ut::writeFile(project.dir + "/Base.lproj/Win.xib", "changed\n"));
  CHECK_EQ(project.build({AllTools}, "fail").exitCode, 65);
  CHECK(!project.has("Base.lproj/Win.nib"));
  CHECK_EQ(project.build().exitCode, 0);
  CHECK(project.has("Base.lproj/Win.nib"));
}

TEST("an interrupted run of the program is done again") {
  Project project;
  project.addInterfaces();
  CHECK_NE(project.build({AllTools, "-jobs", "1"}, "kill").exitCode, 0);
  CHECK(!project.has("Base.lproj/Win.nib"));
  CHECK(!project.has("de.lproj/Win.strings"));
  CHECK_EQ(project.build().exitCode, 0);
  CHECK(project.has("Base.lproj/Win.nib"));
}

TEST("something else in the place of a product stops the build") {
  Project project;
  project.addInterfaces();
  CHECK_EQ(project.build({}).exitCode, 0);
  const std::string nib = project.resources + "/Base.lproj/Win.nib";
  REQUIRE(util::makeDirectories(nib));
  REQUIRE(ut::writeFile(nib + "/mine", "mine\n"));
  ut::RunResult result = project.build();
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "is in the way");
  CHECK(util::pathExists(nib + "/mine"));
  REQUIRE(util::removeTree(nib));

  // A link in the bundle is not followed.
  const std::string outside = ut::tmpDir() + "/outside";
  REQUIRE(util::makeDirectories(outside));
  REQUIRE(util::removeTree(project.resources + "/de.lproj"));
  REQUIRE(util::makeSymlink(outside, project.resources + "/de.lproj"));
  result = project.build();
  CHECK_EQ(result.exitCode, 65);
  CHECK(!util::pathExists(outside + "/Win.strings"));
}

TEST("two files with one product are an error before anything runs") {
  Project project;
  project.addFile("a/Win.xib");
  project.addFile("b/Win.xib");
  const ut::RunResult result = project.build();
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "error: Multiple commands produce '" +
                                 project.resources + "/Win.nib'");
  CHECK(project.calls().empty());
}

TEST("different values of an Info.plist key of interface files are an error") {
  Project project;
  project.addFile("Win.xib");
  // The Info.plist of the project has the key.
  replaceInFile(project.dir + "/Info.plist", "<dict>",
                "<dict>\n<key>UIAppFonts</key><array><string>A.ttf</string>"
                "</array>");
  const std::string font = "STANDIN_PLIST=<key>UIAppFonts</key><array>"
                           "<string>B.ttf</string></array>";
  ut::RunResult result = project.build({AllTools}, "", {font});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "'UIAppFonts' of '");
  CHECK_CONTAINS(result.out, "differs from the value in the Info.plist");

  replaceInFile(project.dir + "/Info.plist", "A.ttf", "B.ttf");
  result = project.build({AllTools}, "", {font});
  CHECK_EQ(result.exitCode, 0);
}

TEST("the path setting of the program") {
  Project project;
  project.addInterfaces();
  const std::string other = ut::tmpDir() + "/other/ibc";
  REQUIRE(util::makeDirectories(util::getDirName(other)));
  REQUIRE(ut::writeFile(other, StandIn, 0755));
  CHECK_EQ(project.build({"IBC_EXEC=" + other}).exitCode, 0);
  CHECK_CONTAINS(project.calls(), other + " --errors");

  // The switch for all programs turns the setting off.
  REQUIRE(ut::writeFile(project.log, ""));
  CHECK_EQ(project
               .build({"IBC_EXEC=" + other,
                       "OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=NO"})
               .exitCode,
           0);
  CHECK(project.calls().empty());
  CHECK(project.has("Base.lproj/Win.xib"));

  ut::RunResult result = project.build({"IBC_EXEC=" + other + "-missing"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "IBC_EXEC is '" + other +
                                 "-missing', which is not a program that can "
                                 "run");

  // Programs of the project are not run: by their path, and by a link.
  const std::string inside = project.dir + "/ibc";
  REQUIRE(ut::writeFile(inside, StandIn, 0755));
  const std::string link = ut::tmpDir() + "/link-to-project";
  REQUIRE(util::makeSymlink(inside, link));

  for (const std::string &path : {inside, std::string("./ibc"), link}) {
    result = project.build({"IBC_EXEC=" + path});
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.out, "which is not used: it is in '");
  }

  CHECK(project.calls().empty());
}

TEST("where the program is found") {
  Project project;
  project.addFile("Win.xib");

  // What xcrun finds, before PATH, also with messages after the path.
  const std::string found = ut::tmpDir() + "/sdk-tools/ibtool";
  REQUIRE(util::makeDirectories(util::getDirName(found)));
  REQUIRE(ut::writeFile(found, StandIn, 0755));
  ut::RunResult result = project.build(
      {AllTools}, "", {"FAKE_FIND=" + found + "\nxcrun: warning: something"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(project.calls(), found + " --errors");
  CHECK_CONTAINS(harness::readToolLog("xcrun-find"), "MacOSX");
  CHECK_CONTAINS(result.out,
                 "warning: using the external program '" + found + "'");

  // A program of the project that xcrun names is not run, and PATH is next.
  const std::string inside = project.dir + "/tools/ibtool";
  REQUIRE(util::makeDirectories(util::getDirName(inside)));
  REQUIRE(ut::writeFile(inside, StandIn, 0755));
  REQUIRE(ut::writeFile(project.log, ""));
  result = project.build({AllTools}, "", {"FAKE_FIND=" + inside});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "note: not using '" + inside + "' of xcrun");
  CHECK_CONTAINS(project.calls(), project.tools + "/ibtool --errors");
  CHECK_NOT_CONTAINS(project.calls(), inside);
}

TEST("programs of relative PATH entries and of the project are not used") {
  skipWithSystemIbtool();
  Project project;
  project.addFile("Win.xib");
  REQUIRE(ut::writeFile(project.dir + "/ibtool", StandIn, 0755));
  // An xcrun of the project is not asked either; the compile steps run the
  // first one of PATH, as they did before.
  REQUIRE(ut::writeFile(
      project.dir + "/xcrun",
      "#!/bin/sh\ncase \"$*\" in *'-f ibtool') echo run >> \"$STANDIN_LOG\" ;; "
      "esac\nexec '" + project.bin + "/xcrun' \"$@\"\n",
      0755));
  std::vector<std::string> env = project.environment();

  // A relative entry is not used either if it leads out of the project.
  for (const std::string &first :
       {std::string("."), std::string(), std::string("../tools"),
        project.dir}) {
    REQUIRE(util::removeTree(project.dir + "/build"));
    REQUIRE(ut::writeFile(project.log, ""));
    env[0] = "PATH=" + first + ":" + project.bin + ":/usr/bin:/bin";
    const ut::RunResult result =
        harness::runProgram({"-alltargets", AllTools}, project.dir, env);
    CHECK_EQ(result.exitCode, 0);
    CHECK_CONTAINS(result.out, "note: not using '");
    CHECK_CONTAINS(result.out, "note: no 'ibtool' found; one with Apple's "
                               "command line would be used (xcrun, PATH or "
                               "IBC_EXEC)");
    CHECK_CONTAINS(result.out, "it is copied as it is");
    CHECK(project.calls().empty());
  }
}

TEST("xcrun and the program get no entries of the project in PATH") {
  Project project;
  project.addFile("Win.xib");
  const std::string wrapper = ut::tmpDir() + "/wrapper";
  const std::string paths = ut::tmpDir() + "/xcrun.path";
  REQUIRE(util::makeDirectories(wrapper));
  REQUIRE(ut::writeFile(
      wrapper + "/xcrun",
      "#!/bin/sh\ncase \"$*\" in *'-f ibtool') echo \"$PATH\" > '" + paths +
          "' ;; esac\nexec '" + project.bin + "/xcrun' \"$@\"\n",
      0755));
  const std::string safe = wrapper + ":" + project.tools + ":" + project.bin +
                           ":/usr/bin:/bin";
  std::vector<std::string> env = project.environment();
  env[0] = "PATH=" + wrapper + ":.::../tools:" + project.dir + ":" +
           project.tools + ":" + project.bin + ":/usr/bin:/bin";
  CHECK_EQ(harness::runProgram({"-alltargets", AllTools}, project.dir, env)
               .exitCode,
           0);
  std::string text;
  REQUIRE(ut::readFile(paths, text));
  CHECK_EQ(text, safe + "\n");
  REQUIRE(ut::readFile(project.log + ".path", text));
  CHECK_EQ(text, safe + "\n");
}

TEST("programs of the build directories are not used") {
  skipWithSystemIbtool();
  Project project;
  project.addFile("Win.xib");

  for (const std::string setting : {"CONFIGURATION_BUILD_DIR", "DSTROOT"}) {
    const std::string dir = ut::tmpDir() + "/" + setting;
    REQUIRE(util::makeDirectories(dir));
    REQUIRE(ut::writeFile(dir + "/ibtool", StandIn, 0755));
    std::vector<std::string> env = project.environment();
    env[0] = "PATH=" + dir + ":" + project.bin + ":/usr/bin:/bin";
    const ut::RunResult result = harness::runProgram(
        {"-alltargets", AllTools, setting + "=" + dir}, project.dir, env);
    CHECK_EQ(result.exitCode, 0);
    CHECK_CONTAINS(result.out, "note: not using '" + dir + "/ibtool'");
    CHECK(project.calls().empty());
  }
}

TEST("the switch on the command line and in the environment") {
  const std::string name = "OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS";
  Project project;
  project.addFile("Win.xib");
  const std::string path = "IBC_EXEC=" + project.tools + "/ibtool";
  const auto runs = [&](const std::vector<std::string> &args,
                        const std::string &environment) {
    REQUIRE(util::removeTree(project.dir + "/build"));
    REQUIRE(ut::writeFile(project.log, ""));
    const ut::RunResult result =
        project.build(args, "", {name + "=" + environment});
    CHECK_EQ(result.exitCode, 0);
    return !project.calls().empty();
  };

  CHECK(runs({}, "YES"));
  CHECK(!runs({}, "NO"));
  CHECK(!runs({path}, "NO"));
  CHECK(runs({name + "=YES"}, "NO"));
  CHECK(!runs({name + "=NO"}, "YES"));
  CHECK(!runs({name + "=NO", path}, ""));

  for (const std::string value : {"yes", "Y", "True", "t", "1", "2"})
    CHECK(runs({name + "=" + value}, ""));

  for (const std::string value : {"no", "N", "False", "f", "0"}) {
    CHECK(!runs({name + "=" + value, path}, ""));
    CHECK(!runs({path}, value));
  }

  // Anything else forbids and is reported.
  CHECK(!runs({name + "=maybe", path}, "YES"));
  const ut::RunResult result = project.build({path}, "", {name + "=on"});
  CHECK_CONTAINS(result.out, "warning: " + name + " is 'on', neither YES nor "
                             "NO; no external program is used");
}

TEST("a project cannot turn external programs on") {
  const std::string name = "OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS";
  Project project;
  project.addFile("Win.xib");
  // In every configuration.
  std::string pbxproj;
  REQUIRE(ut::readFile(project.pbxproj, pbxproj));
  const std::string start = "buildSettings = {";
  const std::string added =
      "\nIBC_EXEC = \"/no/such/ibtool\";\n" + name + " = YES;";

  for (size_t pos = pbxproj.find(start); pos != std::string::npos;
       pos = pbxproj.find(start, pos + added.size()))
    pbxproj.insert(pos + start.size(), added);

  REQUIRE(ut::writeFile(project.pbxproj, pbxproj));
  ut::RunResult result = project.build({});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "note: " + name + " of the project is not "
                             "followed");
  CHECK(project.calls().empty());

  // With the switch of the user, the path of the project counts.
  result = project.build();
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "IBC_EXEC is '/no/such/ibtool'");

  // It can turn them off, unless the command line says otherwise.
  REQUIRE(ut::readFile(project.pbxproj, pbxproj));

  for (size_t pos = pbxproj.find(name + " = YES;"); pos != std::string::npos;
       pos = pbxproj.find(name + " = YES;"))
    pbxproj.replace(pos + name.size(), 7, " = NO; ");

  REQUIRE(ut::writeFile(project.pbxproj, pbxproj));
  result = project.build({"IBC_EXEC=" + project.tools + "/ibtool"}, "",
                         {name + "=YES"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(project.calls().empty());
  CHECK_EQ(project.build({AllTools, "IBC_EXEC=" + project.tools + "/ibtool"})
               .exitCode,
           0);
  CHECK(!project.calls().empty());
}

TEST("a dry run decides like the build, and clean looks for no program") {
  skipWithSystemIbtool();
  Project project;
  project.addInterfaces();

  // Without a program, neither has steps for one.
  std::vector<std::string> env = project.environment();
  env[0] = "PATH=" + project.bin + ":/usr/bin:/bin";
  ut::RunResult result = harness::runProgram(
      {"-alltargets", AllTools, "-dry-run"}, project.dir, env);
  CHECK_EQ(result.exitCode, 0);
  CHECK_NOT_CONTAINS(result.out, "\nCompileXIB ");
  CHECK_NOT_CONTAINS(result.out, "external program");

  // With one that only xcrun knows, both name it.
  const std::string found = ut::tmpDir() + "/sdk-tools/ibtool";
  REQUIRE(util::makeDirectories(util::getDirName(found)));
  REQUIRE(ut::writeFile(found, StandIn, 0755));
  result = project.build({AllTools, "-dry-run"}, "", {"FAKE_FIND=" + found});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "\nCompileXIB ");
  CHECK_CONTAINS(result.out, "\nLinkStoryboards ");
  CHECK_CONTAINS(result.out, found + " --errors");
  CHECK(project.calls().empty());

  CHECK_EQ(project.build().exitCode, 0);
  const std::string before = harness::readToolLog("xcrun-find");
  result = project.build({AllTools, "clean"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(harness::readToolLog("xcrun-find"), before);
  CHECK(!util::pathExists(project.dir + "/build"));
}

TEST("the IBC_ and IBSC_ settings") {
  Project project;
  project.addInterfaces();
  const ut::RunResult result = project.build(
      {AllTools, "-dry-run", "IBC_ERRORS=NO", "IBC_MODULE=Xibs",
       "IBC_OTHER_FLAGS=--one --two", "IBC_FLATTEN_NIBS=NO",
       "IBC_COMPILER_AUTO_ACTIVATE_CUSTOM_FONTS=NO", "IBSC_WARNINGS=NO",
       "IBSC_NOTICES=NO", "IBSC_OTHER_FLAGS=--three", "IBC_PLUGINS=a",
       "IBSC_STRIP_NIBS=YES"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "/ibtool --flatten NO --one --two --warnings "
                             "--notices --module Xibs "
                             "--output-partial-info-plist ");
  CHECK_CONTAINS(result.out,
                 "PartialInfo.plist --target-device mac ");
  CHECK_CONTAINS(result.out,
                 "/ibtool --three --errors --module app "
                 "--output-partial-info-plist ");
  CHECK_CONTAINS(result.out, "/ibtool --three --errors --module app "
                             "--target-device mac ");
  CHECK_CONTAINS(result.out, "warning: the build settings IBC_PLUGINS, "
                             "IBSC_STRIP_NIBS are not passed to '");
}

TEST("a XIB that is compiled without flattening") {
  Project project;
  project.addFile("Win.xib");
  CHECK_EQ(project.build({AllTools, "IBC_FLATTEN_NIBS=NO"}, "flat").exitCode,
           0);
  CHECK(project.has("Win.nib/designable.nib"));
  CHECK(project.has("Win.nib/keyedobjects.nib"));
}

TEST("a newline in the name of a product removes no other file") {
  Project project;
  project.addFile("Wi\nn.xib");
  CHECK_EQ(project.build().exitCode, 0);
  CHECK(project.has("Wi\nn.nib"));
  // The first line of the name.
  REQUIRE(ut::writeFile(project.resources + "/Wi", "mine\n"));
  REQUIRE(ut::writeFile(project.dir + "/Wi\nn.xib", "changed\n"));
  CHECK_EQ(project.build().exitCode, 0);
  CHECK(project.has("Wi"));
}

TEST("the command lines for iOS and Mac Catalyst") {
  Project project;
  project.addInterfaces();
  const ut::RunResult result = project.build(
      {AllTools, "-dry-run", "SDKROOT=iphoneos", "TARGETED_DEVICE_FAMILY=1,2",
       "IPHONEOS_DEPLOYMENT_TARGET=15.0", "CODE_SIGNING_ALLOWED=NO"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out,
                 "--target-device iphone --target-device ipad "
                 "--minimum-deployment-target 15.0 ");
  CHECK_NOT_CONTAINS(result.out, "--platform macosx");

  const ut::RunResult catalyst = project.build(
      {AllTools, "-dry-run", "IS_MACCATALYST=YES",
       "IPHONEOS_DEPLOYMENT_TARGET=15.0", "CODE_SIGNING_ALLOWED=NO"});
  CHECK_EQ(catalyst.exitCode, 0);
  CHECK_CONTAINS(catalyst.out, "--target-device ipad "
                               "--minimum-deployment-target 15.0 ");
  CHECK_CONTAINS(catalyst.out, "--platform macosx");

  // The Mac idiom.
  const ut::RunResult mac = project.build(
      {AllTools, "-dry-run", "IS_MACCATALYST=YES", "CODE_SIGNING_ALLOWED=NO",
       "TARGETED_DEVICE_FAMILY=2,6", "IPHONEOS_DEPLOYMENT_TARGET=15.0"});
  CHECK_CONTAINS(mac.out, "--target-device mac --minimum-deployment-target ");
  CHECK_NOT_CONTAINS(mac.out, "--target-device ipad");
}

TEST("a script after the Resources phase sees the linked storyboard") {
  Project project;
  project.addInterfaces();
  replaceInFile(project.pbxproj, "/* Begin PBXVariantGroup section */",
                "S1 = {isa = PBXShellScriptBuildPhase; buildActionMask = "
                "2147483647; files = (); inputPaths = (); outputPaths = (); "
                "shellPath = /bin/sh; shellScript = \"test -f "
                "\\\"$TARGET_BUILD_DIR/$UNLOCALIZED_RESOURCES_FOLDER_PATH/"
                "Base.lproj/Main.storyboardc/Info.plist\\\"\"; };\n"
                "/* Begin PBXVariantGroup section */");
  replaceInFile(project.pbxproj, "87324E4A3C44983F20860A39,\n\t\t\t);",
                "87324E4A3C44983F20860A39,\nS1,\n\t\t\t);");
  CHECK_EQ(project.build().exitCode, 0);

  // Between two Resources phases with storyboards, it would see none.
  const std::string other = project.addReference("Other.storyboard");
  replaceInFile(project.pbxproj, "/* End PBXBuildFile section */",
                "BX = {isa = PBXBuildFile; fileRef = " + other + "; };\n"
                "/* End PBXBuildFile section */");
  replaceInFile(project.pbxproj, "/* End PBXResourcesBuildPhase section */",
                "R2 = {isa = PBXResourcesBuildPhase; buildActionMask = "
                "2147483647; files = (BX); };\n"
                "/* End PBXResourcesBuildPhase section */");
  replaceInFile(project.pbxproj, "S1,\n\t\t\t);", "S1,\nR2,\n\t\t\t);");
  const ut::RunResult result = project.build();
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "with a script phase between them");
}

TEST("a XIB that becomes a folder is published and removed as a whole") {
  Project project;
  project.addFile("Win.xib");
  CHECK_EQ(project.build({AllTools}, "nibdir").exitCode, 0);
  CHECK(project.has("Win.nib/keyedobjects.nib"));
  CHECK(project.has("Win.nib/keyedobjects-101300.nib"));

  // A file instead of the folder, and the folder again.
  REQUIRE(ut::writeFile(project.dir + "/Win.xib", "changed\n"));
  CHECK_EQ(project.build().exitCode, 0);
  CHECK(util::isRegularFile(project.resources + "/Win.nib"));
  REQUIRE(ut::writeFile(project.dir + "/Win.xib", "again\n"));
  CHECK_EQ(project.build({AllTools}, "nibdir").exitCode, 0);
  CHECK(project.has("Win.nib/keyedobjects.nib"));

  CHECK_EQ(project.build({}).exitCode, 0);
  CHECK(!project.has("Win.nib"));
  CHECK(project.has("Win.xib"));
}

TEST("a build rule for an interface file keeps precedence") {
  Project project;
  project.addInterfaces();
  replaceInFile(project.pbxproj, "/* Begin PBXVariantGroup section */",
                "R1 = {isa = PBXBuildRule; compilerSpec = "
                "com.apple.compilers.proxy.script; fileType = file.xib; "
                "isEditable = 1; outputFiles = "
                "(\"$(DERIVED_FILE_DIR)/$(INPUT_FILE_BASE).out\"); script = "
                "\"echo rule > \\\"$SCRIPT_OUTPUT_FILE_0\\\"\"; };\n"
                "/* Begin PBXVariantGroup section */");
  replaceInFile(project.pbxproj, "buildRules = (\n\t\t\t);",
                "buildRules = (R1);");
  const ut::RunResult result = project.build();
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "RuleScriptExecution");
  CHECK_NOT_CONTAINS(project.calls(), "Win.xib");
  CHECK_CONTAINS(project.calls(), "Main.storyboard");
  CHECK(!project.has("Base.lproj/Win.nib"));
}
