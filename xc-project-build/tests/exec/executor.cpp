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


// Running the steps of a build (src/exec/executor.h, src/exec/state.h),
// with shell commands as steps.

#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "common/base/util/file.h"
#include "exec/executor.h"
#include "exec/state.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A step that appends its name to the file "order" and writes output.
plan::Step makeStep(const std::string &name, const std::string &output,
                    const std::vector<std::string> &inputs =
                        std::vector<std::string>()) {
  plan::Step step;
  step.kind = "Run";
  step.title = name;
  step.dir = ut::tmpDir();
  step.command = {"/bin/sh", "-c",
                  "echo " + name + " >> order" +
                      (output.empty() ? "" : "; echo x > " + output)};
  step.inputs = inputs;

  if (!output.empty())
    step.outputs = {ut::tmpDir() + "/" + output};

  return step;
}

exec::Target makeTarget(const std::string &name,
                        const std::vector<plan::Step> &steps) {
  exec::Target target;
  target.name = name;
  target.projectName = "p";
  target.table.push("OBJROOT", ut::tmpDir() + "/obj");
  target.steps = steps;
  return target;
}

// Runs the targets and returns the names of the steps that ran.
std::string runSteps(const std::vector<exec::Target> &targets,
                     int jobs = 4) {
  // A script step writes its sed and ln below this, not into the home of
  // the user.
  const ut::ScopedEnv cache("XDG_CACHE_HOME",
                            (ut::tmpDir() + "/cache").c_str());
  REQUIRE(util::removeTree(ut::tmpDir() + "/order"));
  exec::Options options;
  options.jobs = jobs;
  std::ostringstream out;
  const std::vector<std::string> failures =
      exec::runBuild(targets, options, out);
  CHECK(failures.empty());
  std::string order;
  ut::readFile(ut::tmpDir() + "/order", order);
  return order;
}

} // unnamed namespace

TEST("the state of a build is kept in OBJROOT") {
  CHECK_EQ(exec::State::getPath("/b/obj"),
           "/b/obj/XCBuildData/osxcross-build-state.txt");
  const std::string path = exec::State::getPath(ut::tmpDir() + "/obj");
  exec::State state;
  state.load(path);
  exec::Record record;
  CHECK(!state.find("k", record));
  record.signature = "s1";
  record.inputs = "i1";
  state.set("k", record);
  state.set("gone", record);
  state.erase("gone");
  REQUIRE(state.save(path));

  exec::State read;
  read.load(path);
  REQUIRE(read.find("k", record));
  CHECK_EQ(record.signature, "s1");
  CHECK_EQ(record.inputs, "i1");
  CHECK(!read.find("gone", record));
}

TEST("a step waits for the step that writes its input") {
  const std::string file = ut::tmpDir() + "/made";
  // The reader comes first in the list, but needs the file.
  plan::Step reader = makeStep("reader", "", {file});
  reader.command[2] = "cat made > /dev/null && echo reader >> order";
  exec::Target target = makeTarget("t", {makeStep("other", ""), reader,
                                         makeStep("writer", "made")});
  // Without the order of the steps, the reader would start before the
  // writer; with -jobs 1, the order of the list decides the rest.
  CHECK_EQ(runSteps({target}, 1), "other\nwriter\nreader\n");
}

TEST("a barrier waits for the earlier steps, later steps wait for it") {
  plan::Step barrier = makeStep("barrier", "");
  barrier.barrier = true;
  plan::Step slow = makeStep("slow", "");
  slow.command[2] = "sleep 0.2; echo slow >> order";
  const exec::Target target =
      makeTarget("t", {slow, barrier, makeStep("late", "")});
  CHECK_EQ(runSteps({target}), "slow\nbarrier\nlate\n");
}

TEST("the steps of a target wait for the targets it depends on") {
  plan::Step slow = makeStep("slow", "");
  slow.command[2] = "sleep 0.2; echo slow >> order";
  exec::Target first = makeTarget("first", {slow});
  exec::Target second = makeTarget("second", {makeStep("second", "")});
  second.dependencies = {0};
  CHECK_EQ(runSteps({first, second}), "slow\nsecond\n");
}

TEST("which steps run again") {
  plan::Step always = makeStep("always", "");
  always.always = true;
  plan::Step sign = makeStep("sign", "");
  sign.barrier = true;
  sign.afterChanges = true;
  REQUIRE(ut::writeFile(ut::tmpDir() + "/input", "1"));
  std::vector<plan::Step> steps = {
      makeStep("compile", "object", {ut::tmpDir() + "/input"}), sign};
  CHECK_EQ(runSteps({makeTarget("t", steps)}), "compile\nsign\n");
  CHECK_EQ(runSteps({makeTarget("t", steps)}), "");

  // A script without outputs runs in every build, but the signing does
  // not run again for it (measured with script-noout); one with outputs
  // makes it run.
  steps.insert(steps.begin(), always);
  CHECK_EQ(runSteps({makeTarget("t", steps)}), "always\n");
  steps[0].outputs = {ut::tmpDir() + "/always-output"};
  CHECK_EQ(runSteps({makeTarget("t", steps)}), "always\nsign\n");

  steps.erase(steps.begin());
  REQUIRE(util::removeTree(ut::tmpDir() + "/object"));
  CHECK_EQ(runSteps({makeTarget("t", steps)}), "compile\nsign\n");

  steps[0].command[2] += " ";
  CHECK_EQ(runSteps({makeTarget("t", steps)}), "compile\nsign\n");
}

TEST("a new version of a tool makes its steps run again") {
  plan::Step step = makeStep("swift", "module");
  step.toolIdentity = "Swift version 6.4";
  CHECK_EQ(runSteps({makeTarget("t", {step})}), "swift\n");
  CHECK_EQ(runSteps({makeTarget("t", {step})}), "");
  step.toolIdentity = "Swift version 6.5";
  CHECK_EQ(runSteps({makeTarget("t", {step})}), "swift\n");
}

// The default of COLOR_DIAGNOSTICS depends on whether the output is a
// terminal; a build into a pipe after one on a terminal runs nothing
// again.
TEST("colors do not make steps run again") {
  plan::Step compile = makeStep("compile", "object");
  compile.command.push_back("sh");
  compile.command.push_back("-fcolor-diagnostics");
  plan::Step script = makeStep("script", "script-output", compile.outputs);
  script.kind = "PhaseScriptExecution";
  exec::Target target = makeTarget("t", {compile, script});
  target.table.push("COLOR_DIAGNOSTICS", "YES");
  // Nothing orders the two steps; -jobs 1 runs them in list order.
  CHECK_EQ(runSteps({target}, 1), "compile\nscript\n");

  target.steps[0].command.back() = "-fno-color-diagnostics";
  target.table.push("COLOR_DIAGNOSTICS", "NO");
  CHECK_EQ(runSteps({target}), "");

  // Other settings still make the script run again.
  target.table.push("OTHER", "1");
  CHECK_EQ(runSteps({target}), "script\n");
}

// The first step copies the state as an interrupted build would leave it.
TEST("a step that was interrupted runs again") {
  const std::string file = exec::State::getPath(ut::tmpDir() + "/obj");
  const plan::Step first = makeStep("compile", "object");
  plan::Step second = first;
  second.command[2] += "; cp " + file + " interrupted";
  REQUIRE(runSteps({makeTarget("t", {first})}) == "compile\n");
  REQUIRE(runSteps({makeTarget("t", {second})}) == "compile\n");
  REQUIRE(util::removeTree(file));
  REQUIRE(rename((ut::tmpDir() + "/interrupted").c_str(), file.c_str()) == 0);

  // The object can be that of the second command.
  CHECK_EQ(runSteps({makeTarget("t", {first})}), "compile\n");
  CHECK_EQ(runSteps({makeTarget("t", {first})}), "");
}

TEST("a step does not take the output of another one for its own") {
  // x.c and x.m have the same object.
  const std::string dir = ut::tmpDir();
  const plan::Step c = makeStep("c", "x");
  const plan::Step m = makeStep("m", "x");
  const plan::Step last = makeStep("last", "x");
  CHECK_EQ(runSteps({makeTarget("t", {c})}), "c\n");
  CHECK_EQ(runSteps({makeTarget("t", {m})}), "m\n");
  CHECK_EQ(runSteps({makeTarget("t", {c})}), "c\n");
  CHECK_EQ(runSteps({makeTarget("t", {c})}), "");

  // Two writers in one build, in the order of the steps.
  CHECK_EQ(runSteps({makeTarget("t", {c, last})}, 1), "last\n");
  CHECK_EQ(runSteps({makeTarget("t", {c, last})}), "");
  CHECK_EQ(runSteps({makeTarget("t", {c})}), "c\n");

  // The other step was interrupted.
  plan::Step bad = m;
  bad.command[2] += "; exit 1";
  std::ostringstream out;
  REQUIRE(exec::runBuild({makeTarget("t", {bad})}, exec::Options(), out)
              .size() == 1);
  CHECK_EQ(runSteps({makeTarget("t", {c})}), "c\n");

  // Directories have no content of their own.
  plan::Step first = makeStep("first", "");
  first.kind = "MkDir";
  first.command = {"/bin/mkdir", "-p", dir + "/d"};
  first.outputs = {dir + "/d"};
  plan::Step second = first;
  second.title = "second";
  runSteps({makeTarget("t", {first})});
  runSteps({makeTarget("t", {second})});
  CHECK_EQ(runSteps({makeTarget("t", {first})}), "");
}

TEST("a state without the writers of the files is still used") {
  const plan::Step step = makeStep("a", "x");
  runSteps({makeTarget("t", {step})});
  const std::string path = exec::State::getPath(ut::tmpDir() + "/obj");
  std::string text;
  REQUIRE(ut::readFile(path, text));
  const size_t line = text.find("writer ");
  REQUIRE(line != std::string::npos);
  text.erase(line, text.find('\n', line) - line + 1);
  REQUIRE(ut::writeFile(path, text));
  CHECK_EQ(runSteps({makeTarget("t", {step})}), "");
}

TEST("a step that has to write its outputs fails without one") {
  const std::string dir = ut::tmpDir();
  plan::Step step = makeStep("swift", "object");
  step.outputs.push_back(dir + "/module");
  step.dependencyFile = dir + "/module.d";
  std::ostringstream unchecked;
  CHECK(exec::runBuild({makeTarget("t", {step})}, exec::Options(), unchecked)
            .empty());

  step.checksOutputs = true;

  for (const std::string name : {"module", "module.d"}) {
    std::ostringstream out;
    CHECK_EQ(exec::runBuild({makeTarget("t", {step})}, exec::Options(), out)
                 .size(),
             1u);
    CHECK_CONTAINS(out.str(), "error: the command did not write " + dir +
                                  "/" + name + "\n");
    step.command[2] += "; echo x > " + name;
  }

  CHECK_EQ(runSteps({makeTarget("t", {step})}), "swift\n");
  CHECK_EQ(runSteps({makeTarget("t", {step})}), "");
}

TEST("a retry does not take the outputs of a failed run for its own") {
  const std::string dir = ut::tmpDir();
  plan::Step step = makeStep("swift", "object");
  step.checksOutputs = true;
  step.dependencyFile = dir + "/object.d";
  step.command[2] = "[ -e second ] || { echo broken > object; echo x > "
                    "object.d; exit 1; }; [ -e third ] && echo x > object; "
                    "echo x > object.d";
  const exec::Target target = makeTarget("t", {step});
  std::ostringstream out;
  REQUIRE(exec::runBuild({target}, exec::Options(), out).size() == 1);
  REQUIRE(ut::writeFile(dir + "/second", ""));
  REQUIRE(exec::runBuild({target}, exec::Options(), out).size() == 1);
  CHECK_CONTAINS(out.str(), "error: the command did not write " + dir +
                                "/object\n");
  REQUIRE(ut::writeFile(dir + "/third", ""));
  CHECK(exec::runBuild({target}, exec::Options(), out).empty());
}

// Something that cannot be removed must not be used.
TEST("a retry fails if it cannot remove the files of a failed run") {
  const std::string dir = ut::tmpDir();
  plan::Step step = makeStep("swift", "object");
  step.incrementalState = {dir + "/record"};
  REQUIRE(util::makeDirectories(dir + "/record/mine"));
  std::ostringstream out;
  REQUIRE(exec::runBuild({makeTarget("t", {step})}, exec::Options(), out)
              .size() == 1);
  CHECK_CONTAINS(out.str(), "error: unable to remove '" + dir + "/record'");
  CHECK(!util::pathExists(dir + "/order"));
  CHECK(util::pathExists(dir + "/record/mine"));
}

TEST("a step only removes old files in the directory of its outputs") {
  const std::string dir = ut::tmpDir();
  REQUIRE(util::makeDirectories(dir + "/mine"));
  REQUIRE(ut::writeFile(dir + "/mine/file", "1"));
  REQUIRE(util::makeDirectories(dir + "/obj/a"));
  REQUIRE(util::makeSymlink(dir + "/mine", dir + "/obj/a/link"));
  REQUIRE(util::makeSymlink(dir + "/mine", dir + "/obj/linked"));

  const struct {
    const char *object;
    const char *file;
  } cases[] = {
      {"obj/a/object", "obj/a/../../mine/file"},
      {"obj/a/object", "obj/a/link/file"},
      {"obj/linked/object", "obj/linked/file"},
  };

  for (const auto &each : cases) {
    ut::Context context(each.file);
    plan::Step step = makeStep("swift", each.object);
    step.outputs.push_back(dir + "/" + each.file);
    step.checksOutputs = true;
    std::ostringstream out;
    CHECK_EQ(exec::runBuild({makeTarget("t", {step})}, exec::Options(), out)
                 .size(),
             1u);
    CHECK_CONTAINS(out.str(), "' is in the way, and not in the build ");
    CHECK(util::pathExists(dir + "/mine/file"));
  }
}

TEST("a retry starts without the state of an incremental compiler") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/input", "1"));
  plan::Step step = makeStep("full", "object", {dir + "/input"});
  step.command[2] = "if [ -e record ]; then echo part >> order; else "
                    "echo full >> order; echo x > object; fi; "
                    "touch record; test ! -e bad";
  step.incrementalState = {dir + "/record"};
  const exec::Target target = makeTarget("t", {step});
  CHECK_EQ(runSteps({target}), "full\n");
  REQUIRE(ut::writeFile(dir + "/input", "2"));
  CHECK_EQ(runSteps({target}), "part\n");

  REQUIRE(ut::writeFile(dir + "/input", "3"));
  REQUIRE(ut::writeFile(dir + "/bad", ""));
  std::ostringstream out;
  REQUIRE(exec::runBuild({target}, exec::Options(), out).size() == 1);
  REQUIRE(util::removeTree(dir + "/bad"));
  CHECK_EQ(runSteps({target}), "full\n");
  CHECK_EQ(runSteps({target}), "");
}

TEST("signing is made up for after a failed build") {
  const std::string input = ut::tmpDir() + "/input";
  plan::Step check = makeStep("check", "");
  check.command[2] = "test ! -e bad";
  check.always = check.barrier = true;
  plan::Step sign = makeStep("sign", "");
  sign.barrier = sign.afterChanges = true;
  const exec::Target target =
      makeTarget("t", {makeStep("copy", "copied", {input}), check, sign});
  REQUIRE(ut::writeFile(input, "1"));
  REQUIRE(runSteps({target}) == "copy\nsign\n");

  REQUIRE(ut::writeFile(input, "2"));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/bad", ""));
  std::ostringstream out;
  REQUIRE(exec::runBuild({target}, exec::Options(), out).size() == 1);

  REQUIRE(util::removeTree(ut::tmpDir() + "/bad"));
  CHECK_EQ(runSteps({target}), "sign\n");
  CHECK_EQ(runSteps({target}), "");
}

TEST("a file that changes while a step runs makes it run again") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/input", "1"));
  REQUIRE(ut::writeFile(dir + "/header", "1"));
  plan::Step compile = makeStep("compile", "object", {dir + "/input"});
  compile.dependencyFile = dir + "/object.d";
  compile.command[2] += "; echo 'dependencies: header' > object.d";
  plan::Step sign = makeStep("sign", "");
  sign.barrier = sign.afterChanges = true;
  // Edits a file once, while the build runs.
  const std::string edit = "; if [ -e edit ]; then sleep 0.05; "
                           "echo 2 > $(cat edit); rm edit; fi";
  plan::Step editing = compile;
  editing.command[2] += edit;

  for (const std::string file : {"input", "header"}) {
    REQUIRE(ut::writeFile(dir + "/edit", file));
    REQUIRE(util::removeTree(dir + "/object"));
    const exec::Target target = makeTarget("t", {editing, sign});
    CHECK_EQ(runSteps({target}), "compile\nsign\n");
    CHECK_EQ(runSteps({target}), "compile\nsign\n");
    CHECK_EQ(runSteps({target}), "");
  }

  // The same after the step, before signing.
  plan::Step late = makeStep("late", "late-output", {dir + "/object"});
  late.command[2] += edit;
  const exec::Target target = makeTarget("t", {compile, late, sign});
  REQUIRE(ut::writeFile(dir + "/edit", "input"));
  CHECK_EQ(runSteps({target}), "compile\nlate\nsign\n");
  CHECK_EQ(runSteps({target}), "compile\nlate\nsign\n");
  CHECK_EQ(runSteps({target}), "");
}

TEST("a changed file that the linker read makes the step run again") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/libf.a", "1"));
  plan::Step link = makeStep("link", "binary");
  link.dependencyFile = dir + "/info.dat";
  link.command[2] += "; printf '\\000ld64\\000\\020" + dir +
                     "/libf.a\\000\\021" + dir +
                     "/libf.dylib\\000\\100binary\\000' > info.dat";
  const exec::Target target = makeTarget("t", {link});
  CHECK_EQ(runSteps({target}), "link\n");
  CHECK_EQ(runSteps({target}), "");
  REQUIRE(ut::writeFile(dir + "/libf.a", "2"));
  CHECK_EQ(runSteps({target}), "link\n");
  // One that the linker did not find comes before the other.
  REQUIRE(ut::writeFile(dir + "/libf.dylib", "1"));
  CHECK_EQ(runSteps({target}), "link\n");
  CHECK_EQ(runSteps({target}), "");
}

// swiftc writes a rule for each output, and a rule can go on in the next
// line.
TEST("a dependency file can have several rules") {
  const std::string dir = ut::tmpDir();
  const std::vector<std::string> files = {"a.swift", "with space", "L",
                                          "l$1.h", "last"};

  for (const std::string &file : files)
    REQUIRE(ut::writeFile(dir + "/" + file, "1"));

  REQUIRE(ut::writeFile(dir + "/rules.d",
                        "a.o : a.swift with\\ space\n"
                        "b\\ c.o: a.swift \\\n  L \\\r\n  l$$1.h\n"
                        "M.swiftmodule : last"));
  plan::Step compile = makeStep("compile", "a.o");
  compile.command[2] += "; echo x > M.swiftmodule";
  compile.dependencyFile = dir + "/rules.d";
  const exec::Target target = makeTarget("t", {compile});
  CHECK_EQ(runSteps({target}), "compile\n");
  CHECK_EQ(runSteps({target}), "");

  for (const std::string &file : files) {
    REQUIRE(ut::writeFile(dir + "/" + file, "2"));
    CHECK_EQ(runSteps({target}), "compile\n");
    CHECK_EQ(runSteps({target}), "");
  }

  // The outputs in front of the colons are not inputs.
  REQUIRE(ut::writeFile(dir + "/M.swiftmodule", "2"));
  CHECK_EQ(runSteps({target}), "");
}

TEST("a file in a copied folder makes the copy run again") {
  const std::string dir = ut::tmpDir();
  REQUIRE(util::makeDirectories(dir + "/folder/sub"));
  REQUIRE(ut::writeFile(dir + "/folder/sub/file", "1"));
  plan::Step copy = makeStep("copy", "");
  copy.command = {"builtin-copy", dir + "/folder", dir + "/out"};
  copy.inputs = {dir + "/folder"};
  copy.outputs = {dir + "/out/folder"};
  const exec::Target target = makeTarget("t", {copy});
  runSteps({target});
  REQUIRE(ut::writeFile(dir + "/folder/sub/file", "2"));
  runSteps({target});
  std::string text;
  REQUIRE(ut::readFile(dir + "/out/folder/sub/file", text));
  CHECK_EQ(text, "2");
}

TEST("files of a bundle that no step makes any more are removed") {
  const std::string dir = ut::tmpDir();
  REQUIRE(util::makeDirectories(dir + "/P.app"));
  REQUIRE(util::makeDirectories(dir + "/outside"));
  REQUIRE(ut::writeFile(dir + "/outside/kept", "1"));
  REQUIRE(util::makeSymlink(dir + "/outside", dir + "/P.app/link"));
  plan::Step sign = makeStep("sign", "");
  sign.barrier = sign.afterChanges = true;
  plan::Step script = makeStep("script", "P.app/script");
  script.kind = "PhaseScriptExecution";
  std::vector<plan::Step> steps = {
      makeStep("a", "P.app/a"), makeStep("b", "P.app/b"),
      makeStep("kept", "P.app/link/kept"), makeStep("other", "other"),
      script, sign};
  exec::Target target = makeTarget("t", steps);
  target.table.push("TARGET_BUILD_DIR", dir);
  target.table.push("WRAPPER_NAME", "P.app");
  runSteps({target});

  target.steps = {steps[0], sign};
  CHECK_EQ(runSteps({target}), "sign\n");
  CHECK(util::pathExists(dir + "/P.app/a"));
  CHECK(!util::pathExists(dir + "/P.app/b"));
  CHECK(util::pathExists(dir + "/outside/kept"));
  CHECK(util::pathExists(dir + "/other"));
  CHECK(util::pathExists(dir + "/P.app/script"));
  CHECK_EQ(runSteps({target}), "");
}

TEST("files of a Swift module that no step makes any more are removed") {
  const std::string products = ut::tmpDir() + "/products";
  const auto makeModule = [&products](const std::string &target,
                                      const std::string &module) {
    plan::Step step = makeStep(target, "products/" + module +
                                           ".swiftmodule/Project/arm64");
    step.usesSwift = true;
    exec::Target t = makeTarget(target, {step});
    t.table.push("BUILT_PRODUCTS_DIR", products);
    return t;
  };

  runSteps({makeModule("a", "M")});
  // Another target takes the name over, in a build without the first one.
  runSteps({makeModule("b", "M")});
  runSteps({makeModule("a", "N")});
  CHECK(util::pathExists(products + "/M.swiftmodule/Project/arm64"));

  runSteps({makeModule("b", "O")});
  CHECK(!util::pathExists(products + "/M.swiftmodule/Project"));
  CHECK(util::pathExists(products + "/N.swiftmodule/Project/arm64"));

  // A file outside of the products and of OBJROOT is left alone.
  exec::Target target = makeModule("b", "O");
  target.table.push("BUILT_PRODUCTS_DIR", ut::tmpDir() + "/other");
  runSteps({target});
  target.steps.clear();
  runSteps({target});
  CHECK(util::pathExists(products + "/O.swiftmodule/Project/arm64"));
}

TEST("only files that a step has made are removed later") {
  const std::string dir = ut::tmpDir();
  const std::string module = dir + "/products/M.swiftmodule";
  const auto makeSwift = [](const std::string &name,
                            const std::string &file) {
    plan::Step step = makeStep(name, "products/M.swiftmodule/" + file);
    step.usesSwift = true;
    return step;
  };
  const auto makeSwiftTarget = [&](const std::vector<plan::Step> &steps) {
    exec::Target target = makeTarget("t", steps);
    target.table.push("BUILT_PRODUCTS_DIR", dir + "/products");
    return target;
  };
  const auto fail = [&](const std::vector<plan::Step> &steps) {
    std::ostringstream out;
    exec::Options options;
    options.jobs = 1;
    REQUIRE(exec::runBuild({makeSwiftTarget(steps)}, options, out).size() ==
            1);
  };
  plan::Step bad = makeStep("bad", "");
  bad.command[2] = "exit 1";
  const plan::Step good = makeSwift("good", "good");
  REQUIRE(util::makeDirectories(module));

  // Files of somebody else: the step for one does not run, and that for the
  // other fails.
  plan::Step broken = makeSwift("broken", "a");
  broken.command[2] = "exit 1";
  REQUIRE(ut::writeFile(module + "/a", "mine"));
  REQUIRE(ut::writeFile(module + "/b", "mine"));
  fail({good, bad, makeSwift("b", "b")});
  fail({good, broken});
  runSteps({makeSwiftTarget({good})});
  CHECK(util::pathExists(module + "/a"));
  CHECK(util::pathExists(module + "/b"));

  // Files of a build that failed: before the error and by the step with it.
  // Those of a successful build stay with the target if the next one fails.
  plan::Step half = makeSwift("half", "half");
  half.command[2] += "; exit 1";
  runSteps({makeSwiftTarget({good, makeSwift("old", "old")})});
  fail({good, makeSwift("new", "new"), half, makeSwift("old", "old")});
  CHECK(util::pathExists(module + "/new"));
  CHECK(util::pathExists(module + "/half"));
  runSteps({makeSwiftTarget({good})});
  CHECK(!util::pathExists(module + "/new"));
  CHECK(!util::pathExists(module + "/half"));
  CHECK(!util::pathExists(module + "/old"));
  CHECK(util::pathExists(module + "/good"));

  // A file that a step has replaced.
  runSteps({makeSwiftTarget({good, makeSwift("a", "a")})});
  runSteps({makeSwiftTarget({good})});
  CHECK(!util::pathExists(module + "/a"));
}

// The new target has not made the file yet.
TEST("a file that goes to another target is not forgotten") {
  const std::string products = ut::tmpDir() + "/products";
  const auto makeSwiftTarget = [&](const std::string &name, bool fails) {
    plan::Step step = makeStep(name, "products/M.swiftmodule/arm64");
    step.usesSwift = true;

    if (fails)
      step.command[2] = "exit 1";

    exec::Target target = makeTarget(name, {step});
    target.table.push("BUILT_PRODUCTS_DIR", products);
    return target;
  };
  exec::Target a = makeSwiftTarget("a", false);
  exec::Target b = makeSwiftTarget("b", true);
  runSteps({a});
  a.steps.clear();
  std::ostringstream out;
  REQUIRE(exec::runBuild({a, b}, exec::Options(), out).size() == 1);
  b.steps.clear();
  runSteps({a, b});
  CHECK(!util::pathExists(products + "/M.swiftmodule"));

  // After the build, it is only one of the new target.
  a = makeSwiftTarget("a", false);
  runSteps({a});
  a.steps.clear();
  runSteps({a, makeSwiftTarget("b", false)});
  runSteps({b});
  CHECK(!util::pathExists(products + "/M.swiftmodule"));
}

// Two targets have the step; the one that is first in the build runs it.
TEST("a target has the files of a shared step that was not needed") {
  const std::string dir = ut::tmpDir() + "/products";
  plan::Step step = makeStep("shared", "products/M.swiftmodule/arm64");
  step.kind = "ProcessXCFramework";
  step.global = true;
  exec::Target a = makeTarget("a", {step});
  exec::Target b = makeTarget("b", {step});
  a.table.push("BUILT_PRODUCTS_DIR", dir);
  b.table.push("BUILT_PRODUCTS_DIR", dir);
  runSteps({a});
  CHECK_EQ(runSteps({b}), "");
  a.steps.clear();
  runSteps({a});
  CHECK(util::pathExists(dir + "/M.swiftmodule/arm64"));
}

// What lies in the place of a file that a build wrote can be of the user.
TEST("only the files of a Swift module are removed") {
  const std::string dir = ut::tmpDir();
  const std::string old = dir + "/products/Old.swiftmodule";
  plan::Step step = makeStep("module", "products/Old.swiftmodule/arm64");
  step.usesSwift = true;
  exec::Target target = makeTarget("t", {step});
  target.table.push("BUILT_PRODUCTS_DIR", dir + "/products");
  const auto rename = [&]() {
    exec::Target renamed = target;
    renamed.steps[0] = makeStep("module", "products/New.swiftmodule/arm64");
    renamed.steps[0].usesSwift = true;
    runSteps({renamed});
  };

  // A directory.
  runSteps({target});
  REQUIRE(util::removeTree(old + "/arm64"));
  REQUIRE(util::makeDirectories(old + "/arm64"));
  REQUIRE(ut::writeFile(old + "/arm64/mine", "1"));
  rename();
  CHECK(util::pathExists(old + "/arm64/mine"));

  // A link to a file: the link goes.
  REQUIRE(util::removeTree(old));
  runSteps({target});
  REQUIRE(ut::writeFile(dir + "/mine", "1"));
  REQUIRE(util::removeTree(old + "/arm64"));
  REQUIRE(util::makeSymlink(dir + "/mine", old + "/arm64"));
  rename();
  CHECK(!util::isSymlink(old + "/arm64"));
  CHECK(util::pathExists(dir + "/mine"));

  // The module is a link to another one.
  runSteps({target});
  REQUIRE(util::removeTree(old));
  REQUIRE(util::makeDirectories(dir + "/products/Other.swiftmodule"));
  REQUIRE(ut::writeFile(dir + "/products/Other.swiftmodule/arm64", "1"));
  REQUIRE(util::makeSymlink("Other.swiftmodule", old));
  rename();
  CHECK(util::pathExists(dir + "/products/Other.swiftmodule/arm64"));
}

// Another target could still import the old module.
TEST("a stale file that cannot be removed stops the build") {
  if (geteuid() == 0)
    SKIP("root can write everywhere");

  const std::string dir = ut::tmpDir();
  const std::string old = dir + "/P.app/old";
  exec::Target target = makeTarget("t", {makeStep("a", "P.app/old/a")});
  target.table.push("TARGET_BUILD_DIR", dir);
  target.table.push("WRAPPER_NAME", "P.app");
  runSteps({target});
  target.steps = {makeStep("b", "P.app/b")};

  // Without permission to write, or to look for the file.
  for (const unsigned mode : {0555u, 0444u}) {
    ut::Context context(std::to_string(mode));
    REQUIRE(util::setMode(old, mode));
    std::ostringstream out;
    const size_t failures =
        exec::runBuild({target}, exec::Options(), out).size();
    REQUIRE(util::setMode(old, 0755));
    CHECK_EQ(failures, 1u);
    CHECK_CONTAINS(out.str(),
                   "error: unable to remove the stale file '" + old + "/a': ");
    CHECK(!util::pathExists(dir + "/P.app/b"));
  }

  // The next build tries it again.
  CHECK_EQ(runSteps({target}), "b\n");
  CHECK(!util::pathExists(old + "/a"));
}

// With an old state, the next build would not remove a file that has become
// stale.
TEST("a state that cannot be written stops the build") {
  if (geteuid() == 0)
    SKIP("root can write everywhere");

  const std::string dir = ut::tmpDir();
  const std::string state = exec::State::getPath(dir + "/obj");
  const exec::Target old = makeTarget("t", {makeStep("a", "x")});
  const exec::Target target =
      makeTarget("t", {makeStep("b", "y"), makeStep("c", "z", {dir + "/y"})});
  runSteps({old});
  const auto build = [&](const exec::Target &t, unsigned directory,
                         unsigned file) {
    REQUIRE(util::removeTree(dir + "/order"));
    REQUIRE(chmod(state.c_str(), file) == 0);
    REQUIRE(util::setMode(util::getDirName(state), directory));
    std::ostringstream out;
    const size_t failures =
        exec::runBuild({t}, exec::Options(), out).size();
    REQUIRE(util::setMode(util::getDirName(state), 0755));
    REQUIRE(chmod(state.c_str(), 0644) == 0);
    CHECK_EQ(out.str().find("error: unable to write '" + state + "'") !=
                 std::string::npos,
             failures != 0);
    return failures != 0;
  };

  // Nothing to write.
  CHECK(!build(old, 0555, 0444));

  // Neither a line at the end nor a new file, before the first step.
  CHECK(build(target, 0555, 0444));
  CHECK(!util::pathExists(dir + "/order"));

  // Only no new file, at the end.
  CHECK(build(target, 0555, 0644));
  CHECK(util::pathExists(dir + "/z"));
  CHECK_EQ(runSteps({target}), "");
}

TEST("after a failure, only compiling goes on") {
  // Measured with two-src: the other sources are compiled, nothing is
  // linked.
  plan::Step bad = makeStep("bad", "");
  bad.command[2] = "echo bad >> order; exit 1";
  plan::Step compile = makeStep("compile", "");
  compile.kind = "CompileC";
  const exec::Target target =
      makeTarget("t", {bad, makeStep("other", ""), compile});
  REQUIRE(util::removeTree(ut::tmpDir() + "/order"));
  exec::Options options;
  options.jobs = 1;
  std::ostringstream out;
  CHECK_EQ(exec::runBuild({target}, options, out).size(), 1u);
  std::string order;
  REQUIRE(ut::readFile(ut::tmpDir() + "/order", order));
  CHECK_EQ(order, "bad\ncompile\n");
}

TEST("a failed step stops the build") {
  plan::Step bad = makeStep("bad", "");
  bad.command[2] = "echo oops; exit 3";
  const exec::Target target =
      makeTarget("t", {bad, makeStep("after", "", {ut::tmpDir() + "/x"})});
  exec::Options options;
  std::ostringstream out;
  const std::vector<std::string> failures =
      exec::runBuild({target}, options, out);
  REQUIRE(failures.size() == 1);
  CHECK_EQ(failures[0], "Run bad (in target 't' from project 'p')");
  CHECK_CONTAINS(out.str(), "Run bad (in target 't' from project 'p')\n"
                            "    cd " +
                                ut::tmpDir() + "\n    /bin/sh -c echo\\ "
                                               "oops\\;\\ exit\\ 3\noops\n\n");
}
