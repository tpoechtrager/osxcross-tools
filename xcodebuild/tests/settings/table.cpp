/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


// Build settings and the expansion of references (src/settings/table.h).

#include <string>
#include <vector>

#include "settings/table.h"
#include "test-framework/test.h"

namespace {

std::string join(const std::vector<std::string> &strings) {
  std::string text;

  for (size_t i = 0; i < strings.size(); ++i)
    text += (i ? "|" : "") + strings[i];

  return text;
}

void push(settings::Table &table, const std::string &key,
          const std::string &value) {
  settings::Assignment assignment;
  REQUIRE(settings::parseKey(key, assignment));
  assignment.value = value;
  table.push(assignment);
}

std::string modified(const std::string &modifier, std::string value) {
  if (!settings::applyModifier(modifier, value))
    return "unknown";

  return value;
}

} // unnamed namespace

TEST("references in all three forms") {
  settings::Table table;
  table.push("NAME", "tool");
  table.push("A", "$(NAME) ${NAME} $NAME $NAME.c $(NAME)x");
  CHECK_EQ(table.get("A"), "tool tool tool tool.c toolx");
  CHECK_EQ(table.get("MISSING"), "");
  CHECK_EQ(table.expand("$(UNSET)/$(NAME)"), "/tool");
}

TEST("references inside the names of references") {
  settings::Table table;
  table.push("CONFIGURATION", "Debug");
  table.push("FLAGS_Debug", "-O0");
  table.push("FLAGS_Release", "-Os");
  table.push("X", "$(FLAGS_$(CONFIGURATION))");
  table.push("Y", "${FLAGS_${CONFIGURATION}}");
  CHECK_EQ(table.get("X"), "-O0");
  CHECK_EQ(table.get("Y"), "-O0");
}

TEST("dollar signs that are not references") {
  settings::Table table;
  table.push("A", "cost: 5$");
  table.push("B", "$(unterminated");
  table.push("C", "$1 $- $");
  CHECK_EQ(table.get("A"), "cost: 5$");
  CHECK_EQ(table.get("B"), "");
  CHECK_EQ(join(table.getNames()), "A|C");
  CHECK_EQ(table.get("C"), "$1 $- $");
}

TEST("$$ is a dollar sign") {
  // Measured: J1 = a$$b prints a$b, J3 = cost: 5$ prints cost: 5$.
  settings::Table table;
  table.push("B", "b");
  table.push("J1", "a$$b");
  table.push("J2", "$$(B) $$$(B) $$$$");
  CHECK_EQ(table.get("J1"), "a$b");
  CHECK_EQ(table.get("J2"), "$(B) $b $$");
}

TEST("settings with unresolvable references are not listed") {
  // Measured: G2 = $(G3) with G3 = $(G2), J2 = $( and
  // BASENAME = $(SRCROOT/foo.txt:base) are missing in -showBuildSettings,
  // G1 = $(G1) self is listed as " self".
  settings::Table table;
  table.push("G1", "$(G1) self");
  table.push("G2", "$(G3)");
  table.push("G3", "$(G2)");
  table.push("J2", "$(");
  table.push("BASENAME", "$(SRCROOT/foo.txt:base)");
  table.push("EMPTY_NAME", "$()");
  table.push("USES_G2", "x $(G2)");
  table.push("FINE", "fine");
  CHECK_EQ(join(table.getNames()), "FINE|G1");
  CHECK_EQ(table.get("G1"), " self");
  CHECK_EQ(table.get("G2"), "");
  CHECK_EQ(table.get("J2"), "");
  CHECK_EQ(table.get("BASENAME"), "");
  CHECK_EQ(table.get("USES_G2"), "x ");
}

TEST("a setting is valid again when the assignment that broke it is gone") {
  settings::Table table;
  push(table, "X", "ok");
  push(table, "X[config=Debug]", "$(");
  CHECK_EQ(join(table.getNames()), "X");
  settings::ConditionValues values;
  values.set("config", "Debug");
  table.setConditionValues(values);
  CHECK_EQ(join(table.getNames()), "");
  values.set("config", "Release");
  table.setConditionValues(values);
  CHECK_EQ(join(table.getNames()), "X");
}

TEST("empty settings of the project are not listed") {
  // Measured with modifiers: S1 = $(M2:suffix) with M2 = a/b/ is missing
  // from -showBuildSettings, BUILD_STYLE with its empty default is there.
  settings::Table table;
  push(table, "BUILD_STYLE", "");
  push(table, "M2", "dir");
  table.markProjectLevels();
  push(table, "M2", "a/b/");
  push(table, "S1", "$(M2:suffix)");
  push(table, "S2", "$(M2:dir)");
  CHECK_EQ(join(table.getNames()), "BUILD_STYLE|M2|S2");
  CHECK(table.isDefined("S1"));

  // Also a default that the project sets to an empty value (measured with
  // INSTALL_PATH = "" in a tool target of m3-misc).
  push(table, "M2", "");
  CHECK_EQ(join(table.getNames()), "BUILD_STYLE|S2");
}

TEST("the last assignment wins") {
  settings::Table table;
  table.push("A", "one");
  table.push("A", "two");
  CHECK_EQ(table.get("A"), "two");
}

TEST("$(inherited) continues down the chain") {
  settings::Table table;
  table.push("OTHER_CFLAGS", "-DFROM_BASE=1");
  table.push("OTHER_CFLAGS", "$(inherited) -DFROM_PROJECT=1");
  table.push("OTHER_CFLAGS", "${inherited} -DFROM_TARGET=1");
  CHECK_EQ(table.get("OTHER_CFLAGS"),
           "-DFROM_BASE=1 -DFROM_PROJECT=1 -DFROM_TARGET=1");

  settings::Table empty;
  empty.push("A", "$(inherited) x");
  CHECK_EQ(empty.get("A"), " x");
  CHECK_EQ(empty.expand("$(inherited)"), "");
}

TEST("conditions select assignments") {
  settings::Table table;
  push(table, "MY_ARCH", "default");
  push(table, "MY_ARCH[arch=x86_64]", "intel");
  push(table, "MY_ARCH[arch=arm64]", "arm");
  push(table, "MY_ARCH[sdk=macosx*][arch=arm64]", "mac-arm");
  push(table, "MY_CFG[config=Release]", "release");

  CHECK_EQ(table.get("MY_ARCH"), "default");
  CHECK(!table.isDefined("MY_CFG"));
  CHECK_EQ(join(table.getNames()), "MY_ARCH");

  settings::ConditionValues values;
  values.set("sdk", "macosx26.0");
  values.set("arch", "arm64");
  values.set("config", "Release");
  table.setConditionValues(values);
  CHECK_EQ(table.get("MY_ARCH"), "mac-arm");
  CHECK_EQ(table.get("MY_CFG"), "release");
  CHECK_EQ(join(table.getNames()), "MY_ARCH|MY_CFG");

  values.set("arch", "x86_64");
  table.setConditionValues(values);
  CHECK_EQ(table.get("MY_ARCH"), "intel");
  CHECK_EQ(table.getConditionValues().get("arch")[0], "x86_64");
}

TEST("$(inherited) in a conditional assignment") {
  settings::Table table;
  push(table, "D", "base");
  push(table, "D[arch=x86_64]", "$(inherited) x86");
  settings::ConditionValues values;
  values.set("arch", "x86_64");
  table.setConditionValues(values);
  CHECK_EQ(table.get("D"), "base x86");
}

TEST("references that refer to themselves are empty and reported") {
  settings::Table table;
  table.push("G1", "$(G1) self");
  table.push("G2", "$(G3)");
  table.push("G3", "$(G2)");
  CHECK_EQ(table.get("G1"), " self");
  CHECK_EQ(table.get("G2"), "");
  CHECK_EQ(join(table.getWarnings()),
           "the value of G1 refers to itself|"
           "the value of G2 refers to itself");
}

TEST("a reference to its own setting is empty, not the value below") {
  settings::Table table;
  table.push("PATH_LIST", "/usr/bin");
  table.push("PATH_LIST", "/opt/bin:$(PATH_LIST)");
  CHECK_EQ(table.get("PATH_LIST"), "/opt/bin:");
  CHECK_EQ(join(table.getWarnings()),
           "the value of PATH_LIST refers to itself");
}

TEST("settings that refer to one setting many times") {
  // Each level doubles the references; without caching the values of
  // the settings, this takes 2^40 steps.
  settings::Table table;

  for (int i = 0; i < 40; ++i)
    table.push("D" + std::to_string(i),
               "$(D" + std::to_string(i + 1) + ")$(D" +
                   std::to_string(i + 1) + ")");

  table.push("D40", "");
  table.push("C1", "$(C2)$(C2)$(D0)");
  table.push("C2", "$(C1)");
  CHECK_EQ(table.get("D0"), "");
  CHECK_EQ(table.get("C1"), "");
  CHECK_EQ(join(table.getWarnings()), "the value of C1 refers to itself");
  CHECK_EQ(join(table.getNames()).find("C1"), std::string::npos);
}

TEST("$(inherited) many times in settings that refer to themselves") {
  // Found by fuzzing: each assignment uses $(inherited) twice and, in a
  // cycle, its own name, so the values are not cached.
  settings::Table table;

  for (int i = 0; i < 40; ++i)
    table.push("P", "$(inherited)$(inherited)$(P)");

  table.push("Q", "q");
  CHECK_EQ(table.get("P"), "");
  CHECK_EQ(table.get("Q"), "q");
  CHECK_EQ(join(table.getWarnings()),
           "the value of P refers to itself|"
           "the value of P needs too many steps");
  CHECK_EQ(join(table.getNames()), "Q");
}

TEST("a value with a cycle repeated at many levels, up to the step limit") {
  // Each level uses the one below twice and refers to its own setting, so
  // no level is cached. A level costs one step, its self-reference one
  // more: 15 levels take 3 * 2^15 - 2 = 98302 steps and give 2^15 "a".
  // With 16 levels the steps run out at 100000; counting the steps in the
  // same order (depth first, left to right) gives the 33332 "a" before.
  for (int levels = 15; levels <= 16; ++levels) {
    settings::Table table;
    table.push("X", "a");

    for (int i = 0; i < levels; ++i)
      table.push("X", "$(inherited)$(inherited)$(X)");

    table.push("Y", "y");
    const std::string expected(levels == 15 ? 32768 : 33332, 'a');
    CHECK_EQ(table.get("X"), expected);
    // A new expansion counts its steps from 0 again.
    CHECK_EQ(table.expand("$(X)"), expected);
    CHECK_EQ(join(table.getNames()), "Y");
    CHECK_EQ(join(table.getWarnings()),
             levels == 15 ? "the value of X refers to itself"
                          : "the value of X refers to itself|"
                            "the value of X needs too many steps");
  }
}

TEST("references nested too deeply are empty and reported") {
  settings::Table table;
  table.push("X", "x");
  std::string deep = "a";

  for (int i = 0; i < 100000; ++i)
    deep += "$(";

  deep += "X" + std::string(100000, ')');
  table.push("A", deep);
  table.push("B", "$(X)$(X)");
  CHECK_EQ(table.get("A"), "a");
  CHECK_EQ(table.get("B"), "xx");
  CHECK_EQ(join(table.getWarnings()),
           "references are nested too deeply in the value of A");

  // A chain of settings counts as nesting, too.
  settings::Table chain;

  for (int i = 0; i < 1000; ++i)
    chain.push("L" + std::to_string(i), "$(L" + std::to_string(i + 1) + ")");

  chain.push("L1000", "end");
  CHECK_EQ(chain.get("L0"), "");
  CHECK_EQ(chain.get("L900"), "end");
  CHECK_EQ(join(chain.getWarnings()),
           "references are nested too deeply in the value of L499");
}

TEST("modifiers in a reference") {
  settings::Table table;
  table.push("MODS", "Hello World");
  table.push("H1", "a/b/c.tar.gz");
  table.push("NUM", "1");
  table.push("A", "$(MODS:upper) $(MODS:lower) $(H1:file:base:upper)");
  table.push("B", "$(NOPE:default=x y) $(H$(NUM):suffix)");
  table.push("C", "$(H1:nonsense)");
  CHECK_EQ(table.get("A"), "HELLO WORLD hello world C.TAR");
  CHECK_EQ(table.get("B"), "x y .gz");
  CHECK_EQ(table.get("C"), "a/b/c.tar.gz");
  CHECK_EQ(join(table.getWarnings()),
           "unknown modifier 'nonsense' in $(H1:nonsense)");
}

TEST("identifier modifiers") {
  CHECK_EQ(modified("identifier", "Hello World-2.0"), "Hello_World_2_0");
  CHECK_EQ(modified("identifier", "9lives"), "_9lives");
  CHECK_EQ(modified("identifier", "\xc3\xa4x"), "_x");
  CHECK_EQ(modified("identifier", "\xc3\xa4" "1"), "_1");
  CHECK_EQ(modified("c99extidentifier", "Hello World"), "Hello_World");
  CHECK_EQ(modified("c99extidentifier", "\xc3\xa4x"), "\xc3\xa4x");
  // Measured: a/b/c.tar.gz gives a-b-c-tar-gz.
  CHECK_EQ(modified("rfc1034identifier", "a/b/c.tar.gz"), "a-b-c-tar-gz");
  CHECK_EQ(modified("rfc1034identifier", "Hello World_2.0"),
           "Hello-World-2-0");
  CHECK_EQ(modified("rfc1034identifier", "\xc3\xa4x"), "-x");
}

TEST("path modifiers") {
  CHECK_EQ(modified("base", "a/b/c.tar.gz"), "c.tar");
  CHECK_EQ(modified("file", "a/b/c.tar.gz"), "c.tar.gz");
  // Measured: the slash stays.
  CHECK_EQ(modified("dir", "a/b/c.tar.gz"), "a/b/");
  CHECK_EQ(modified("suffix", "a/b/c.tar.gz"), ".gz");
  CHECK_EQ(modified("suffix", "a/b.d/c"), "");
  CHECK_EQ(modified("suffix", ".profile"), "");
  CHECK_EQ(modified("base", ".profile"), ".profile");
  CHECK_EQ(modified("file", "a/b/"), "");
  CHECK_EQ(modified("base", "a/b/"), "");
  CHECK_EQ(modified("suffix", "a/b/"), "");
  CHECK_EQ(modified("dir", "a/b/"), "a/b/");
  CHECK_EQ(modified("dir", "/abs/dir/file.tar.gz"), "/abs/dir/");
  CHECK_EQ(modified("dir", "/a"), "/");
  CHECK_EQ(modified("dir", "a"), "./");
  CHECK_EQ(modified("base", "name"), "name");
  CHECK_EQ(modified("suffix", "name"), "");
  CHECK_EQ(modified("standardizepath", "/a/./b/../c//d/"), "/a/c/d");
  CHECK_EQ(modified("standardizepath", "a/../../b"), "../b");
  CHECK_EQ(modified("standardizepath", "/../a"), "/a");
  CHECK_EQ(modified("standardizepath", "./"), ".");
  CHECK_EQ(modified("standardizepath", ""), "");
  // Measured: the value /a/b/c/d with relativeto=/a/b gives ../..
  CHECK_EQ(modified("relativeto=/a/b", "/a/b/c/d"), "../..");
  CHECK_EQ(modified("relativeto=/a/b/c", "/a/b/x"), "../c");
  CHECK_EQ(modified("relativeto=/a/b", "/a/b"), ".");
  CHECK_EQ(modified("relativeto=/a/b/c/d", "/a/b"), "c/d");
}

TEST("other modifiers") {
  CHECK_EQ(modified("quote", "a \"b\" c\\d 'e'"),
           "a\\ \\\"b\\\"\\ c\\\\d\\ \\'e\\'");
  CHECK_EQ(modified("default=x", ""), "x");
  CHECK_EQ(modified("default=x", "y"), "y");
  CHECK_EQ(modified("default=", ""), "");
  CHECK_EQ(modified("lower", "\xc3\x84" "Bc"), "\xc3\x84" "bc");
  CHECK_EQ(modified("unknown", "x"), "unknown");
}

TEST("lists from arrays") {
  // Measured with -showBuildSettings: OTHER_LDFLAGS = ("-a", "b c", "d\"e")
  // prints -a b c d"e.
  CHECK_EQ(settings::joinList({"-a", "b c", "d\"e"}), "-a b c d\"e");
  CHECK_EQ(settings::joinList({"-DB1=\"x\"", "f\\g"}), "-DB1=\"x\" f\\g");
  CHECK_EQ(settings::joinList({}), "");
}

TEST("lists split at spaces, with quotes and backslashes") {
  CHECK_EQ(join(settings::splitList("  -a \"b c\" 'd e'\tf\\ g \"h\\\"i\" ")),
           "-a|b c|d e|f g|h\"i");
  CHECK_EQ(join(settings::splitList("\"\" x")), "|x");
  CHECK_EQ(join(settings::splitList("")), "");
  // The Ld line of Apple's build log for OTHER_LDFLAGS = ("-a", "b c",
  // "d\"e") has the arguments -a b c de.
  CHECK_EQ(join(settings::splitList(
               settings::joinList({"-a", "b c", "d\"e"}))),
           "-a|b|c|de");
}
