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


// The actions install, installhdrs and archive. The layout of DSTROOT, of the
// build directory and of the archive is that of Xcode 27.3 for these
// projects.

#include <string>
#include <vector>

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common/base/util/file.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// INSTALL_OWNER is $(USER), and only the user itself can be given the files.
std::string getUserEntry() {
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  return std::string("USER=") + user->pw_name;
}

// Runs the copy of a project in dir with the fake tools; DSTROOT, SYMROOT
// and OBJROOT are dst, sym and obj in dir.
ut::RunResult install(const std::string &dir, std::vector<std::string> args) {
  args.insert(args.end(), {"DSTROOT=" + dir + "/dst", "SYMROOT=" + dir +
                           "/sym", "OBJROOT=" + dir + "/obj"});
  return harness::runProgram(
      args, dir, {"PATH=" + harness::makeFakeToolchain() + ":/usr/bin:/bin",
       getUserEntry()});
}

std::string getLink(const std::string &path) {
  std::string target;
  return util::readLink(path, target) ? target : std::string();
}

unsigned getMode(const std::string &path) {
  struct stat info;
  REQUIRE(stat(path.c_str(), &info) == 0);
  return info.st_mode & 07777;
}

} // unnamed namespace

TEST("install builds into DSTROOT and links from the build directory") {
  const std::string dir = harness::copyProject("multi-target");
  const ut::RunResult result = install(dir, {"-alltargets", "install"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "** INSTALL SUCCEEDED **");

  // Util and Core have SKIP_INSTALL = YES; the headers of an absolute folder
  // are installed all the same.
  CHECK(util::isRegularFile(dir + "/dst/Applications/App.app/Contents/MacOS/"
                                  "App"));
  CHECK(util::isRegularFile(dir + "/dst/usr/local/include/util.h"));
  CHECK(util::isRegularFile(dir + "/obj/UninstalledProducts/macosx/"
                                  "libUtil.a"));
  CHECK_EQ(getLink(dir + "/sym/Release/App.app"),
           "../../dst/Applications/App.app");
  CHECK_EQ(getLink(dir + "/sym/Release/Core.framework"),
           "../../obj/UninstalledProducts/macosx/Core.framework");
  CHECK_EQ(getLink(dir + "/sym/Release/libUtil.a"),
           "../../obj/UninstalledProducts/macosx/libUtil.a");
  CHECK(!util::pathExists(dir + "/dst/.xc-project-build-directory"));

  // Installed products are stripped, by their STRIP_STYLE.
  const std::string strip = harness::readToolLog("strip");
  CHECK_CONTAINS(strip, "strip -D " + dir + "/dst/Applications/App.app/"
                                            "Contents/MacOS/App\n");
  CHECK_CONTAINS(strip, "strip -D -S " + dir +
                            "/obj/UninstalledProducts/macosx/libUtil.a\n");
  CHECK_CONTAINS(result.out, "SetMode u+w,go-w,a+rX " + dir +
                                 "/dst/Applications/App.app ");
  CHECK_CONTAINS(result.out, "SetOwnerAndGroup ");
}

TEST("INSTALL_MODE_FLAG sets the mode, and another owner fails") {
  const std::string dir = harness::copyProject("tool");
  CHECK_EQ(install(dir, {"install", "INSTALL_MODE_FLAG=go-rx"}).exitCode, 0);
  CHECK_EQ(getMode(dir + "/dst/usr/local/bin/tool") & 077, 0u);

  if (geteuid() == 0)
    SKIP("root can give a file to another user");

  const std::string other = harness::copyProject("cxx-tool");
  const ut::RunResult result =
      install(other, {"install", "INSTALL_OWNER=root"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "** INSTALL FAILED **");
  CHECK_CONTAINS(result.err, "SetOwnerAndGroup root");
}

TEST("a build after an install does not write into DSTROOT") {
  const std::string dir = harness::copyProject("tool");
  CHECK_EQ(install(dir, {"build"}).exitCode, 0);
  CHECK(!util::isSymlink(dir + "/sym/Release/tool"));
  CHECK_EQ(install(dir, {"install"}).exitCode, 0);
  CHECK_EQ(getLink(dir + "/sym/Release/tool"), "../../dst/usr/local/bin/tool");
  REQUIRE(ut::writeFile(dir + "/dst/usr/local/bin/tool", "installed", 0755));
  CHECK_EQ(install(dir, {"build"}).exitCode, 0);
  CHECK(!util::isSymlink(dir + "/sym/Release/tool"));
  std::string content;
  CHECK(ut::readFile(dir + "/dst/usr/local/bin/tool", content));
  CHECK_EQ(content, "installed");
}

TEST("clean leaves DSTROOT") {
  const std::string dir = harness::copyProject("tool");
  CHECK_EQ(install(dir, {"-alltargets", "install"}).exitCode, 0);
  CHECK_EQ(install(dir, {"-alltargets", "clean"}).exitCode, 0);
  CHECK(util::isRegularFile(dir + "/dst/usr/local/bin/tool"));
  CHECK(!util::pathExists(dir + "/sym"));
}

TEST("an empty INSTALL_PATH installs nothing") {
  const std::string dir = harness::copyProject("tool");
  CHECK_EQ(install(dir, {"install", "INSTALL_PATH="}).exitCode, 0);
  CHECK(util::isRegularFile(dir + "/obj/UninstalledProducts/macosx/tool"));
  CHECK(!util::pathExists(dir + "/dst/usr"));
}

TEST("DEPLOYMENT_LOCATION installs without postprocessing") {
  const std::string dir = harness::copyProject("tool");
  CHECK_EQ(install(dir, {"DEPLOYMENT_LOCATION=YES"}).exitCode, 0);
  CHECK(util::isRegularFile(dir + "/dst/usr/local/bin/tool"));
  CHECK_EQ(getLink(dir + "/sym/Release/tool"), "../../dst/usr/local/bin/tool");
  CHECK_EQ(harness::readToolLog("strip"), "");
}

TEST("installhdrs copies the headers of a framework only") {
  const std::string dir = harness::copyProject("framework");
  const ut::RunResult result =
      install(dir, {"installhdrs", "SKIP_INSTALL=NO"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "** INSTALL HEADERS SUCCEEDED **");
  const std::string framework = dir + "/dst/Library/Frameworks/MyFW.framework";
  CHECK(util::isRegularFile(framework + "/Versions/A/Headers/MyThing.h"));
  CHECK(util::isRegularFile(framework + "/Versions/A/Modules/"
                                        "module.modulemap"));
  CHECK_EQ(getLink(framework + "/Headers"), "Versions/Current/Headers");
  CHECK(!util::isSymlink(framework + "/MyFW"));
  CHECK(!util::isSymlink(framework + "/Resources"));
  CHECK_EQ(getLink(dir + "/sym/Release/MyFW.framework"),
           "../../dst/Library/Frameworks/MyFW.framework");
  CHECK_EQ(harness::readToolLog("clang"), "");
}
