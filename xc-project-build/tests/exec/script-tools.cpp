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


// The sed and ln that scripts find in front of PATH (src/exec/script-tools.h).

#include <string>
#include <vector>

#include <cstdio>

#include <unistd.h>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "exec/script-tools.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

// The directory of the programs, written once for each test.
std::string getTools() {
  const std::string dir = ut::tmpDir() + "/tools";
  REQUIRE(exec::writeScriptTools(dir, /*sed=*/true, /*ln=*/true));
  return dir;
}

// Programs that only print their arguments, each in brackets, and exit with 3.
std::string getPrinters() {
  const std::string dir = ut::tmpDir() + "/printers";

  for (const char *name : {"/sed", "/ln"})
    REQUIRE(ut::writeFile(dir + name,
                          "#!/bin/sh\n"
                          "for a in \"$@\"; do printf '[%s]' \"$a\"; done\n"
                          "exit 3\n",
                          0755));

  return dir;
}

// The arguments with which the next program in PATH runs.
std::string translate(const std::string &name,
                      std::vector<std::string> args) {
  const std::string tools = getTools();
  args.insert(args.begin(), tools + "/" + name);
  const ut::RunResult r =
      ut::runProcess(args, {"PATH=" + tools + ":" + getPrinters()});
  CHECK_EQ(r.exitCode, 3);
  CHECK_EQ(r.err, "");
  return r.out;
}

// Runs a script of the shell with the PATH that xc-project-build gives
// scripts on this host.
ut::RunResult runScript(const std::string &script) {
  const ut::ScopedEnv cache("XDG_CACHE_HOME",
                            (ut::tmpDir() + "/cache").c_str());
  const ut::ScopedEnv path("PATH", "/usr/bin:/bin");
  std::vector<std::string> environment;
  exec::addScriptTools(environment);

  if (environment.empty())
    environment.push_back("PATH=/usr/bin:/bin");

  return ut::runProcess({"/bin/sh", "-c", script}, environment, std::string(),
                        ut::tmpDir());
}

std::string read(const std::string &name) {
  std::string content;
  CHECK(ut::readFile(ut::tmpDir() + "/" + name, content));
  return content;
}

} // unnamed namespace

TEST("the directory is below the cache directory of the user") {
  const ut::ScopedEnv cache("XDG_CACHE_HOME", "relative");
  const ut::ScopedEnv home("HOME", ut::tmpDir().c_str());
  const ut::ScopedEnv path("PATH", "/usr/bin:/bin");
  std::vector<std::string> environment;
  exec::addScriptTools(environment);
#if defined(__linux__) || defined(__OpenBSD__)
  // One directory for each set of programs: a host with a shared home
  // directory gets only its own.
#ifdef __linux__
  const std::string set = "sed-ln";
#else
  const std::string set = "sed";
#endif
  REQUIRE(environment.size() == 1);
  CHECK_EQ(environment[0], "PATH=" + ut::tmpDir() +
                               "/.cache/xc-project-build/script-tools/" + set +
                               ":/usr/bin:/bin");
#else
  CHECK(environment.empty());
#endif

  // Without a directory that PATH can name, scripts keep their PATH.
  const ut::ScopedEnv colon("HOME", "/a:b");
  environment.clear();
  exec::addScriptTools(environment);
  CHECK(environment.empty());
}

#ifdef __linux__
TEST("a BSD sed in PATH gets its arguments unchanged") {
  const std::string bin = ut::tmpDir() + "/bsd";
  REQUIRE(ut::writeFile(bin + "/sed",
                        "#!/bin/sh\n"
                        "echo 'sed: illegal option -- -' >&2\n"
                        "exit 1\n",
                        0755));
  const ut::ScopedEnv cache("XDG_CACHE_HOME",
                            (ut::tmpDir() + "/cache").c_str());
  const ut::ScopedEnv path("PATH", (bin + ":/usr/bin:/bin").c_str());
  std::vector<std::string> environment;
  exec::addScriptTools(environment);
  const std::string dir =
      ut::tmpDir() + "/cache/xc-project-build/script-tools/ln";
  REQUIRE(environment.size() == 1);
  CHECK_EQ(environment[0], "PATH=" + dir + ":" + bin + ":/usr/bin:/bin");
  CHECK(!ut::pathExists(dir + "/sed"));
  CHECK(util::isExecutable(dir + "/ln"));
}
#endif

TEST("sed loses the empty suffix of -i") {
  CHECK_EQ(translate("sed", {"-i", "", "-e", "s/a/b/", "f"}),
           "[-i][-e][s/a/b/][f]");
  CHECK_EQ(translate("sed", {"-E", "-i", "", "s/a/b/", "f"}),
           "[-E][-i][s/a/b/][f]");
  CHECK_EQ(translate("sed", {"-Ei", "", "s/a/b/", "f"}),
           "[-Ei][s/a/b/][f]");
  CHECK_EQ(translate("sed", {"-e", "s/a/b/", "-i", "", "f"}),
           "[-e][s/a/b/][-i][f]");
}

TEST("sed keeps the other arguments") {
  // GNU forms.
  CHECK_EQ(translate("sed", {"-i", "-e", "s/a/b/", "f"}),
           "[-i][-e][s/a/b/][f]");
  CHECK_EQ(translate("sed", {"-i.bak", "s/a/b/", "f"}),
           "[-i.bak][s/a/b/][f]");
  CHECK_EQ(translate("sed", {"--in-place", "", "f"}), "[--in-place][][f]");
  // Empty arguments that are no suffix of -i.
  CHECK_EQ(translate("sed", {"-e", "-i", "", "f"}), "[-e][-i][][f]");
  CHECK_EQ(translate("sed", {"-f", "-i", ""}), "[-f][-i][]");
  CHECK_EQ(translate("sed", {"--expression", "-i", ""}),
           "[--expression][-i][]");
  CHECK_EQ(translate("sed", {"p", "-i", ""}), "[p][-i][]");
  CHECK_EQ(translate("sed", {"--", "-i", ""}), "[--][-i][]");
  CHECK_EQ(translate("sed", {""}), "[]");
  CHECK_EQ(translate("sed", {}), "");
  CHECK_EQ(translate("sed", {"-e", "a b\nc  *", "a file", "$x '\""}),
           "[-e][a b\nc  *][a file][$x '\"]");
}

TEST("ln -h becomes -n") {
  CHECK_EQ(translate("ln", {"-sfh", "a", "b"}), "[-sfn][a][b]");
  CHECK_EQ(translate("ln", {"-h", "-f", "-s", "a b", ""}),
           "[-n][-f][-s][a b][]");
}

TEST("ln keeps the other arguments") {
  CHECK_EQ(translate("ln", {"-sfn", "a", "b"}), "[-sfn][a][b]");
  CHECK_EQ(translate("ln", {"-S.h", "-t", "-h", "a"}), "[-S.h][-t][-h][a]");
  CHECK_EQ(translate("ln", {"-fthome", "a"}), "[-fthome][a]");
  CHECK_EQ(translate("ln", {"--suffix", "-h", "a"}), "[--suffix][-h][a]");
  CHECK_EQ(translate("ln", {"-s", "a", "-h"}), "[-s][a][-h]");
  CHECK_EQ(translate("ln", {"--", "-h", "b"}), "[--][-h][b]");
}

TEST("the forms of macOS work with the programs of the host") {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/a file", "a\n"));
  const ut::RunResult sed = runScript("sed -i '' -e s/a/b/ 'a file'");
  CHECK_EQ(sed.exitCode, 0);
  CHECK_EQ(sed.err, "");
  CHECK_EQ(read("a file"), "b\n");
  CHECK(!ut::pathExists(ut::tmpDir() + "/a file-e"));

  // Without -h, ln would put the link into the directory of the old one.
  const ut::RunResult ln =
      runScript("mkdir one two && ln -s one link && ln -sfh two link");
  CHECK_EQ(ln.exitCode, 0);
  std::string target;
  CHECK(util::readLink(ut::tmpDir() + "/link", target));
  CHECK_EQ(target, "two");
  CHECK(!ut::pathExists(ut::tmpDir() + "/one/two"));
}

TEST("GNU forms work with the programs of the host") {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/f", "a\n"));
  CHECK_EQ(runScript("sed -i.bak -e s/a/b/ f").exitCode, 0);
  CHECK_EQ(read("f"), "b\n");
  CHECK_EQ(read("f.bak"), "a\n");
}

TEST("the status of the program is passed on") {
  CHECK(runScript("sed -i '' -e s/a/b/ missing").exitCode != 0);
  CHECK(runScript("ln missing link").exitCode != 0);

  REQUIRE(ut::writeFile(ut::tmpDir() + "/bin/sed", "#!/bin/sh\nkill $$\n",
                        0755));
  const std::string tools = getTools();
  const ut::RunResult r = ut::runProcess(
      {tools + "/sed"}, {"PATH=" + ut::tmpDir() + "/bin"});
  CHECK(r.termSignal != 0);

  const ut::RunResult none =
      ut::runProcess({tools + "/ln"}, {"PATH=" + tools});
  CHECK_EQ(none.exitCode, 127);
  CHECK_EQ(none.err, "ln: not found\n");
}

TEST("the programs of several directories do not start each other") {
  const std::string tools = getTools();
  const std::string other = ut::tmpDir() + "/other";
  REQUIRE(exec::writeScriptTools(other, /*sed=*/true, /*ln=*/false));
  CHECK(!ut::pathExists(other + "/ln"));
  const std::string path = "PATH=" + tools + ":" + other + ":" + tools + ":" +
                           other + ":" + getPrinters();
  const ut::RunResult r =
      ut::runProcess({tools + "/sed", "-i", "", "p"}, {path});
  CHECK_EQ(r.exitCode, 3);
  CHECK_EQ(r.out, "[-i][p]");
}

TEST("a program does not start itself without the marker") {
  const std::string tools = getTools();
  REQUIRE(platform::removeFile(tools + "/.xc-project-build-tools"));
  REQUIRE(util::makeSymlink(tools, ut::tmpDir() + "/again"));
  const ut::RunResult r = ut::runProcess(
      {tools + "/sed", "p"}, {"PATH=" + tools + ":" + ut::tmpDir() +
                              "/again:" + getPrinters()});
  CHECK_EQ(r.exitCode, 3);
  CHECK_EQ(r.out, "[p]");
}

TEST("the programs are written again only if they differ") {
  const std::string tools = getTools();
  REQUIRE(ut::writeFile(tools + "/sed", "old\n"));
  getTools();
  std::string content;
  CHECK(ut::readFile(tools + "/sed", content));
  CHECK_CONTAINS(content, "#!/bin/sh\n");
  CHECK(util::isExecutable(tools + "/sed"));

  std::vector<std::string> names;
  CHECK(util::listDirectory(tools, names));
  CHECK_EQ(names.size(), 3u);
}

TEST("writing the programs does not touch other files") {
  const std::string tools = ut::tmpDir() + "/tools";
  REQUIRE(util::makeDirectories(tools));
  // A link at the name that the program of this process could pick for a
  // temporary file.
  const std::string other = ut::tmpDir() + "/other";
  REQUIRE(ut::writeFile(other, "mine\n", 0600));
  REQUIRE(util::makeSymlink(other,
                            tools + "/sed." + std::to_string(getpid())));
  REQUIRE(exec::writeScriptTools(tools, /*sed=*/true, /*ln=*/false));
  std::string content;
  CHECK(ut::readFile(other, content));
  CHECK_EQ(content, "mine\n");
  CHECK(util::isSymlink(tools + "/sed." + std::to_string(getpid())));
  CHECK(util::isExecutable(tools + "/sed"));
}

#ifndef __APPLE__
TEST("the tools are those next to the program, then those in PATH") {
  const std::string own = ut::tmpDir() + "/own";
  const std::string bin = ut::tmpDir() + "/bin";
  const std::string links = ut::tmpDir() + "/links";

  for (const std::string &file :
       {own + "/plutil", bin + "/plutil", bin + "/PlistBuddy",
        links + "/PlistBuddy"})
    REQUIRE(ut::writeFile(file, "#!/bin/sh\necho " + file + "\n", 0755));

  // The links of an outer build are skipped, and relative entries.
  REQUIRE(ut::writeFile(links + "/.xc-project-build-tools", ""));
  const ut::ScopedEnv cache("XDG_CACHE_HOME",
                            (ut::tmpDir() + "/cache").c_str());
  const ut::ScopedEnv path("PATH",
                           ("relative:" + links + ":" + bin).c_str());
  const plan::ScriptTools tools =
      exec::findScriptTools(own + "/xc-project-build");
  REQUIRE(tools.tools.size() == 2);
  CHECK_EQ(tools.tools[0].name, "plutil");
  CHECK_EQ(tools.tools[0].path, own + "/plutil");
  CHECK_EQ(tools.tools[1].name, "PlistBuddy");
  CHECK_EQ(tools.tools[1].path, bin + "/PlistBuddy");
  CHECK_CONTAINS(tools.directory,
                 "/cache/xc-project-build/script-tools/");
}

TEST("scripts find the tools, and the signature follows them") {
  const std::string bin = ut::tmpDir() + "/bin";
  REQUIRE(ut::writeFile(bin + "/plutil", "#!/bin/sh\necho first\n", 0755));
  const ut::ScopedEnv cache("XDG_CACHE_HOME",
                            (ut::tmpDir() + "/cache").c_str());
  const ut::ScopedEnv path("PATH", (bin + ":/usr/bin:/bin").c_str());
  const std::string program = ut::tmpDir() + "/own/xc-project-build";
  const plan::ScriptTools tools = exec::findScriptTools(program);
  REQUIRE(!tools.tools.empty());

  // A PATH that the environment has stays behind the tools.
  std::vector<std::string> environment = {"PATH=/x:/usr/bin:/bin"};
  exec::addScriptTools(environment, tools);
  REQUIRE(environment.size() == 1);
  CHECK_EQ(environment[0],
           "PATH=" + tools.directory + ":/x:/usr/bin:/bin");
  const ut::RunResult r =
      ut::runProcess({"/bin/sh", "-c", "plutil"}, environment);
  CHECK_EQ(r.out, "first\n");

  const std::string signature = exec::getScriptToolsSignature(tools);
  CHECK_EQ(exec::getScriptToolsSignature(exec::findScriptTools(program)),
           signature);

  // Replaced at the same path, then removed.
  REQUIRE(ut::writeFile(bin + "/new", "#!/bin/sh\necho second\n", 0755));
  REQUIRE(rename((bin + "/new").c_str(), (bin + "/plutil").c_str()) == 0);
  const std::string replaced =
      exec::getScriptToolsSignature(exec::findScriptTools(program));
  CHECK(replaced != signature);
  REQUIRE(platform::removeFile(bin + "/plutil"));
  CHECK(exec::getScriptToolsSignature(exec::findScriptTools(program)) !=
        replaced);
}
#endif
