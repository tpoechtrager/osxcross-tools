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


// The steps that xc-project-build does itself (src/exec/builtin.h).

#include <cstdint>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "exec/builtin.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

plan::Step makeStep(const std::string &kind,
                    const std::vector<std::string> &command,
                    const std::string &title = std::string()) {
  plan::Step step;
  step.kind = kind;
  step.title = title;
  step.command = command;

  // As in the plan, a step without a command writes its first output.
  if (command.empty())
    step.outputs = {title};

  return step;
}

bool run(const plan::Step &step, std::string &error) {
  return exec::runBuiltin(step, settings::Table(), error);
}

unsigned getMode(const std::string &path) {
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(path, /*followLinks=*/false, info));
  return info.mode;
}

} // unnamed namespace

TEST("which steps are builtin") {
  CHECK(exec::isBuiltin(makeStep("WriteAuxiliaryFile", {}, "/x")));
  CHECK(exec::isBuiltin(makeStep("MkDir", {"/bin/mkdir", "-p", "/x"})));
  CHECK(exec::isBuiltin(makeStep("SymLink", {"/bin/ln", "-sfh", "A", "/x"})));
  CHECK(exec::isBuiltin(makeStep("Touch", {"/usr/bin/touch", "-c", "/x"})));
  CHECK(exec::isBuiltin(makeStep("CpResource", {"builtin-copy", "a", "b"})));
  CHECK(exec::isBuiltin(makeStep("CopyPlistFile", {"builtin-copyPlist"})));
  CHECK(!exec::isBuiltin(makeStep("CompileC", {"xcrun", "clang"})));
  CHECK(!exec::isBuiltin(makeStep("CodeSign", {"codesign", "-s", "-"})));
}

TEST("a file is written only if its content changes") {
  const std::string path = ut::tmpDir() + "/a/b/list.txt";
  plan::Step step = makeStep("WriteAuxiliaryFile", {}, path);
  step.content = "one\n";
  std::string error;
  REQUIRE(run(step, error));
  std::string content;
  REQUIRE(ut::readFile(path, content));
  CHECK_EQ(content, "one\n");

  struct timespec times[2] = {{1000, 0}, {1000, 0}};
  REQUIRE(utimensat(AT_FDCWD, path.c_str(), times, 0) == 0);
  REQUIRE(run(step, error));
  int64_t time = 0;
  REQUIRE(util::getModificationTime(path, time));
  CHECK_EQ(time, int64_t(1000000000000));

  step.content = "two\n";
  REQUIRE(run(step, error));
  REQUIRE(ut::readFile(path, content));
  CHECK_EQ(content, "two\n");
}

// Script-<id>.sh in Apple's build directory has the mode rwxr-xr-x.
TEST("a script is written as a program") {
  const std::string path = ut::tmpDir() + "/Script-1.sh";
  plan::Step step = makeStep("WriteAuxiliaryFile", {}, path);
  step.content = "#!/bin/sh\necho\n";
  std::string error;
  REQUIRE(run(step, error));
  struct stat st;
  REQUIRE(stat(path.c_str(), &st) == 0);
  CHECK_EQ(st.st_mode & 0777u, 0755u);
}

TEST("directories, links and touch") {
  const std::string dir = ut::tmpDir() + "/My.framework/Versions";
  std::string error;
  REQUIRE(run(makeStep("MkDir", {"/bin/mkdir", "-p", dir}), error));
  CHECK(util::isDirectory(dir));
  REQUIRE(run(makeStep("CreateBuildDirectory",
                       {"builtin-create-build-directory",
                        ut::tmpDir() + "/products"}),
              error));
  CHECK(util::isDirectory(ut::tmpDir() + "/products"));

  for (const char *value : {"A", "B"})
    REQUIRE(run(makeStep("SymLink",
                         {"/bin/ln", "-sfh", value, dir + "/Current"}),
                error));

  std::string target;
  REQUIRE(util::readLink(dir + "/Current", target));
  CHECK_EQ(target, "B");

  const std::string bundle = ut::tmpDir() + "/My.framework";
  struct timespec times[2] = {{1000, 0}, {1000, 0}};
  REQUIRE(utimensat(AT_FDCWD, bundle.c_str(), times, 0) == 0);
  REQUIRE(run(makeStep("Touch", {"/usr/bin/touch", "-c", bundle}), error));
  int64_t time = 0;
  REQUIRE(util::getModificationTime(bundle, time));
  CHECK(time > int64_t(1000000000000));
  // -c: nothing is created.
  REQUIRE(run(makeStep("Touch", {"/usr/bin/touch", "-c",
                                 ut::tmpDir() + "/none"}),
              error));
  CHECK(!util::pathExists(ut::tmpDir() + "/none"));
}

// The options of builtin-copy in Apple's log for an embedded framework.
TEST("a framework is copied without its headers") {
  const std::string from = ut::tmpDir() + "/products/Core.framework";
  REQUIRE(ut::writeFile(from + "/Versions/A/Core", "binary", 0755));
  REQUIRE(ut::writeFile(from + "/Versions/A/Headers/Core.h", "header"));
  REQUIRE(ut::writeFile(from + "/Versions/A/Resources/Info.plist", "info"));
  const std::string to = ut::tmpDir() + "/App.app/Contents/Frameworks";
  REQUIRE(ut::writeFile(to + "/Core.framework/old", "stale"));
  std::string error;
  REQUIRE(run(makeStep("Copy",
                       {"builtin-copy", "-exclude", ".DS_Store", "-exclude",
                        "Headers", "-exclude", "*.tbd",
                        "-strip-unsigned-binaries", "-strip-deterministic",
                        "-strip-tool", "strip", "-resolve-src-symlinks",
                        "-remove-static-executable", from, to}),
              error));
  CHECK(util::isRegularFile(to + "/Core.framework/Versions/A/Core"));
  CHECK(util::isRegularFile(to +
                            "/Core.framework/Versions/A/Resources/Info.plist"));
  CHECK(!util::pathExists(to + "/Core.framework/Versions/A/Headers"));
  CHECK(!util::pathExists(to + "/Core.framework/old"));

  CHECK(!run(makeStep("Copy", {"builtin-copy", ut::tmpDir() + "/none", to}),
             error));
  CHECK_CONTAINS(error, "/none: No such file or directory");
}

TEST("a folder is not copied into itself") {
  const std::string dir = ut::tmpDir() + "/project";
  REQUIRE(ut::writeFile(dir + "/a.txt", "data"));
  std::string error;
  CHECK(!run(makeStep("Copy", {"builtin-copy", dir, dir + "/build"}), error));
  CHECK_CONTAINS(error, "into itself");
  CHECK(!run(makeStep("Copy", {"builtin-copy", dir + "/a.txt", dir}), error));
  CHECK_CONTAINS(error, "into itself");
  CHECK(util::isRegularFile(dir + "/a.txt"));
}

TEST("a source that is a link is copied as the file it points to") {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/real.txt", "data"));
  const std::string link = ut::tmpDir() + "/data.txt";
  REQUIRE(util::makeSymlink(ut::tmpDir() + "/real.txt", link));
  std::string error;
  REQUIRE(run(makeStep("CpResource",
                       {"builtin-copy", "-resolve-src-symlinks", link,
                        ut::tmpDir() + "/out"}),
              error));
  CHECK(util::isRegularFile(ut::tmpDir() + "/out/data.txt"));
  CHECK(!util::isSymlink(ut::tmpDir() + "/out/data.txt"));

  REQUIRE(run(makeStep("Copy", {"builtin-copy", "-rename", link,
                                ut::tmpDir() + "/out/new.txt"}),
              error));
  CHECK(util::isRegularFile(ut::tmpDir() + "/out/new.txt"));

  // Only one link is followed.
  REQUIRE(util::makeSymlink("data.txt", ut::tmpDir() + "/second"));
  REQUIRE(run(makeStep("CpResource",
                       {"builtin-copy", "-resolve-src-symlinks",
                        ut::tmpDir() + "/second", ut::tmpDir() + "/out"}),
              error));
  std::string target;
  REQUIRE(util::readLink(ut::tmpDir() + "/out/second", target));
  CHECK_EQ(target, ut::tmpDir() + "/real.txt");
}

// Apple's build turns the 19 bytes of the Localizable.strings of the app
// project into 40 bytes: a byte order mark and 19 UTF-16 code units.
TEST("a strings file becomes UTF-16") {
  const std::string source = ut::tmpDir() + "/en.lproj/Localizable.strings";
  REQUIRE(ut::writeFile(source, "\"hello\" = \"Hello\";\n"));
  const std::string dir = ut::tmpDir() + "/out/en.lproj";
  std::string error;
  REQUIRE(run(makeStep("CopyStringsFile",
                       {"builtin-copyStrings", "--validate",
                        "--outputencoding", "UTF-16", "--outfilename",
                        "Localizable.strings", "--outdir", dir, "--",
                        source}),
              error));
  std::string content;
  REQUIRE(ut::readFile(dir + "/Localizable.strings", content));
  CHECK_EQ(content.size(), 40u);
  CHECK_EQ(content.substr(0, 4), std::string("\xff\xfe\"\0", 4));
}

TEST("the encodings of strings files") {
  std::string out;
  std::string error;
  auto convert = [&](const std::string &text, const std::string &encoding) {
    return exec::convertStrings(text, encoding, out, error);
  };
  const std::string text = "\xef\xbb\xbf\xc3\xa4\xf0\x9f\x98\x80";
  REQUIRE(convert(text, "UTF-16"));
  CHECK_EQ(out, std::string("\xff\xfe\xe4\0\x3d\xd8\x00\xde", 8));
  REQUIRE(convert(text, "UTF-16BE"));
  CHECK_EQ(out, std::string("\0\xe4\xd8\x3d\xde\0", 6));
  REQUIRE(convert(text, "UTF-16LE"));
  CHECK_EQ(out, std::string("\xe4\0\x3d\xd8\x00\xde", 6));
  REQUIRE(convert(text, "UTF-8"));
  CHECK_EQ(out, text.substr(3));
  REQUIRE(convert(std::string("\xfe\xff\0a", 4), "UTF-16"));
  CHECK_EQ(out, std::string("\xff\xfe" "a\0", 4));
  REQUIRE(convert(std::string("\xff\xfe" "a\0", 4), "UTF-16"));
  CHECK_EQ(out, std::string("\xff\xfe" "a\0", 4));
  REQUIRE(convert("", "UTF-16"));
  CHECK_EQ(out, "");
  CHECK(!convert("\xc3", "UTF-16"));
  CHECK(!convert(std::string("\xff\xfe" "a", 3), "UTF-16"));
  CHECK(!convert("\xff\xfe", "UTF-16"));
  CHECK(!convert("a", "xml"));

  plist::Value value;
  REQUIRE(convert("\"a\" = \"b\";\n", "binary"));
  CHECK_EQ(out.substr(0, 8), "bplist00");
  REQUIRE(plist::parse(out, value));
  CHECK_EQ(value["a"].string, "b");
  CHECK(!convert("\"a\" = ", "binary"));
  REQUIRE(convert("a = b;", "xml1"));
  CHECK_CONTAINS(out, "<key>a</key>\n\t<string>b</string>");
}

TEST("property lists are copied or converted, and strings files checked") {
  const std::string dir = ut::tmpDir();
  std::string error;
  std::string content;
  auto copy = [&](std::vector<std::string> command, const std::string &name,
                  const std::string &text) {
    REQUIRE(ut::writeFile(dir + "/" + name, text));

    for (const std::string &arg :
         {std::string("--outdir"), dir + "/out", std::string("--"),
          dir + "/" + name})
      command.push_back(arg);

    return run(makeStep("Copy", command), error) &&
           ut::readFile(dir + "/out/" + name, content);
  };
  const std::string xml = "<plist><dict><key>a</key><string>b</string>"
                          "</dict></plist>";
  REQUIRE(copy({"builtin-copyPlist"}, "a.plist", xml));
  CHECK_EQ(content, xml);
  REQUIRE(copy({"builtin-copyPlist"}, "b.plist", "not a plist <"));

  for (const std::string &text : {xml, std::string("{ a = b; }")}) {
    REQUIRE(copy({"builtin-copyPlist", "--convert", "binary1"}, "c.plist",
                 text));
    CHECK_EQ(content.substr(0, 8), "bplist00");
  }

  CHECK(!copy({"builtin-copyPlist", "--convert", "binary1"}, "d.plist", ""));
  CHECK(!copy({"builtin-copyPlist", "--convert", "binary1"}, "e.plist",
              "not a plist <"));
  CHECK(!copy({"builtin-copyStrings", "--validate"}, "a.strings",
              "\"a\" = "));
  REQUIRE(copy({"builtin-copyStrings", "--validate"}, "b.strings", ""));
  CHECK_EQ(content, "");
}

TEST("copies get the modes 755 and 644") {
  const std::string from = ut::tmpDir() + "/D";
  REQUIRE(ut::writeFile(from + "/program", "p", 0700));
  REQUIRE(ut::writeFile(from + "/data", "d", 0664));
  REQUIRE(ut::writeFile(from + "/group", "g", 0610));
  REQUIRE(util::makeSymlink("missing", from + "/link"));
  std::string error;
  REQUIRE(run(makeStep("CpResource",
                       {"builtin-copy", from, ut::tmpDir() + "/out"}),
              error));
  const std::string to = ut::tmpDir() + "/out/D";
  CHECK_EQ(getMode(to), 0755u);
  CHECK_EQ(getMode(to + "/program"), 0755u);
  CHECK_EQ(getMode(to + "/data"), 0644u);
  CHECK_EQ(getMode(to + "/group"), 0644u);
  CHECK(util::isSymlink(to + "/link"));
}

TEST("entitlements are written as planned") {
  plan::Step step = makeStep(
      "ProcessProductPackaging",
      {"builtin-productPackagingUtility", "-entitlements", "-format", "xml",
       "-o", ut::tmpDir() + "/tool.xcent"});
  step.content = "<plist/>\n";
  std::string error;
  REQUIRE(run(step, error));
  std::string content;
  REQUIRE(ut::readFile(ut::tmpDir() + "/tool.xcent", content));
  CHECK_EQ(content, "<plist/>\n");

  step.command.insert(step.command.begin() + 1,
                      ut::tmpDir() + "/missing.entitlements");
  CHECK(!run(step, error));
  CHECK_CONTAINS(error, "missing.entitlements\" could not be opened");
}

TEST("entitlements in DER") {
  const std::string file = ut::tmpDir() + "/a.xcent";
  REQUIRE(ut::writeFile(file, "<plist version=\"1.0\"><dict><key>a</key>"
                              "<true/></dict></plist>"));
  plan::Step step = makeStep("ProcessProductPackagingDER",
                             {"/usr/bin/derq", "query", "-f", "xml", "-i",
                              file, "-o", file + ".der", "--raw"});
  step.inputs = {file};
  step.outputs = {file + ".der"};
  std::string error;
  REQUIRE(run(step, error));
  std::string der;
  REQUIRE(ut::readFile(file + ".der", der));
  CHECK_EQ(der, std::string("\x70\x0d\x02\x01\x01\xb0\x08\x30\x06\x0c\x01"
                            "a\x01\x01\xff"));
}

TEST("an unknown builtin command") {
  std::string error;
  CHECK(!run(makeStep("X", {"builtin-nope"}), error));
  CHECK_EQ(error, "unknown builtin command 'builtin-nope'");
}
