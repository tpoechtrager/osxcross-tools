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


// Build settings and the expansion of references (src/settings/table.h).

#include <algorithm>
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
  REQUIRE(settings::parseKey(key, /*xcconfig=*/true, assignment));
  assignment.value = value;
  table.push(assignment);
}

// The values of the settings of an xcconfig, one "NAME = value" per line,
// as "NAME=value|...", sorted by name.
std::string values(const std::vector<std::string> &lines) {
  settings::Table table;

  for (const std::string &line : lines) {
    const size_t equals = line.find(" = ");
    REQUIRE(equals != std::string::npos);
    push(table, line.substr(0, equals), line.substr(equals + 3));
  }

  settings::ConditionValues conditions;
  conditions.set("config", "Release");
  table.setConditionValues(conditions);
  std::vector<std::string> names;

  for (const std::string &line : lines) {
    const std::string name = line.substr(0, line.find_first_of(" ["));

    if (std::find(names.begin(), names.end(), name) == names.end())
      names.push_back(name);
  }

  std::sort(names.begin(), names.end());
  std::string text;

  for (const std::string &name : names)
    text += (text.empty() ? "" : "|") + name + "=" + table.get(name);

  CHECK_EQ(join(table.getWarnings()), "");
  return text;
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
  table.push("A", "$(NAME) ${NAME} $NAME $NAME/c $(NAME)x $[NAME]");
  CHECK_EQ(table.get("A"), "tool tool tool tool/c toolx tool");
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

TEST("the name of a reference without parentheses") {
  // Measured: the name may have dots, and one $(...) can be its last part.
  // Without a value, the reference stays as it is.
  settings::Table table;
  table.push("A", "1");
  table.push("A2", "a2");
  table.push("B", "2");
  table.push("U.V", "uv");
  CHECK_EQ(table.expand("$A. $U.V $Z $Z:lower"), "$A. uv $Z $Z:lower");
  CHECK_EQ(table.expand("$A$(B)x $A$(Z)$(B) $A${B} $A$B"), "a2x 12 12 12");
  CHECK_EQ(table.expand("$Z$(B) $A.$(B) $A$() $A2$()."), "$Z2 $A.2 1 a2.");
  CHECK_EQ(table.expand("$inherited $(inherited)"), "$inherited ");
}

TEST("references that Xcode does not reject") {
  // All measured. "http:/$()/x" is the usual way to write a URL in an
  // .xcconfig file.
  settings::Table table;
  table.push("A", "v/w.q");
  CHECK_EQ(table.expand("http:/$()/x"), "http://x");
  CHECK_EQ(table.expand("$(A/x)1 $(a b)2 $(A.b)3 $(a b:default=z)4"),
           "1 2 3 z4");
  // The end of the text closes a reference.
  CHECK_EQ(table.expand("$(A"), "v/w.q");
  CHECK_EQ(table.expand("x $(A y"), "x ");
  CHECK_EQ(table.expand("$(Z:default=$(A"), "v/w.q");
  CHECK_EQ(table.expand("$(A:dir=x"), "x/w.q");
  CHECK_EQ(table.expand("$(A:upper"), "v/w.q");
}

TEST("a backslash before a reference") {
  // Measured: "\\$" starts no reference, but in the argument of a modifier
  // it does, and a backslash at the end of a value is doubled.
  settings::Table table;
  table.push("A", "v");
  CHECK_EQ(table.expand("\\$(A) \\\\$(A) \\$$"), "\\$(A) \\\\v \\$$");
  CHECK_EQ(table.expand("$(Z:default=\\$(A))"), "\\v");
  CHECK_EQ(table.expand("x\\"), "x\\\\");
  CHECK_EQ(table.expand("x\\\\"), "x\\\\");
}

TEST("environment variables") {
  // Measured: only references see them, and they can refer to settings.
  settings::Table table;
  table.pushEnvironment("CC", "mycc");
  table.pushEnvironment("NAME", "env");
  table.pushEnvironment("SELF", "$(SELF)$(NAME)");
  table.push("NAME", "tool");
  table.push("A", "$(CC) $NAME $(SELF)");
  table.push("CFLAGS", "$(inherited)x");
  CHECK_EQ(table.get("A"), "mycc tool tool");
  CHECK_EQ(table.get("CC"), "");
  CHECK(!table.isDefined("CC"));
  CHECK_EQ(join(table.getNames()), "A|CFLAGS|NAME");
}

TEST("dollar signs that are not references") {
  settings::Table table;
  table.push("A", "cost: 5$");
  table.push("C", "$1 $- $");
  CHECK_EQ(table.get("A"), "cost: 5$");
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

TEST("settings with empty references are not listed") {
  // Measured: J2 = $( and BASENAME = $(SRCROOT/foo.txt:base) are missing
  // in -showBuildSettings, G1 = $(G1) self is listed as " self", and so
  // is R3 = $(G2)r as "r" with G2 = $(G3) and G3 = $(G2), which are empty.
  settings::Table table;
  table.push("FINE", "fine");
  // Empty values of the project levels are not listed.
  table.markProjectLevels();
  table.push("G1", "$(G1) self");
  table.push("G2", "$(G3)");
  table.push("G3", "$(G2)");
  table.push("J2", "$(");
  table.push("BASENAME", "$(SRCROOT/foo.txt:base)");
  table.push("EMPTY_NAME", "$()");
  table.push("USES_G2", "x $(G2)");
  CHECK_EQ(join(table.getNames()), "FINE|G1|USES_G2");
  CHECK_EQ(table.get("G1"), " self");
  CHECK_EQ(table.get("G2"), "");
  CHECK_EQ(table.get("J2"), "");
  CHECK_EQ(table.get("BASENAME"), "");
  CHECK_EQ(table.get("USES_G2"), "x ");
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
  CHECK_EQ(join(table.getNames()), "BUILD_STYLE");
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

// All measured with Apple's xcodebuild (Xcode 26.6) in an xcconfig given
// with -xcconfig to -showBuildSettings; the release configuration.
TEST("a reference to a setting being expanded is the value below") {
  CHECK_EQ(values({"PATH_LIST = /usr/bin",
                   "PATH_LIST = /opt/bin:$(PATH_LIST)"}),
           "PATH_LIST=/opt/bin:/usr/bin");
  CHECK_EQ(values({"V = v", "V = $V w"}), "V=v w");
  CHECK_EQ(values({"W = w", "W = $(inherited) $W w2"}), "W=w w w2");
  CHECK_EQ(values({"A = 1", "A = $A 2", "A = $A 3"}), "A=1 2 3");
  CHECK_EQ(values({"C = 1", "C = $(C) $C 2"}), "C=1 1 2");
  CHECK_EQ(values({"I = $(I)x", "I = $I y"}), "I=x y");
  CHECK_EQ(values({"O = o", "O = $O$O", "O = $O-$O"}), "O=oo-oo");
  CHECK_EQ(values({"Q = q", "Q = $(Q:upper) $Q"}), "Q=Q q");
  CHECK_EQ(values({"T = t", "T = $T $(inherited)", "T = $T $(inherited)"}),
           "T=t t t t");
  CHECK_EQ(values({"U = u", "U = x$U"}), "U=xu");
  CHECK_EQ(values({"W = w", "W = $(inherited)$(W)", "R7 = $(W)x"}),
           "R7=wwx|W=ww");
  CHECK_EQ(values({"J = j", "J = $J k", "K = $J", "K2 = ${J}"}),
           "J=j k|K=j k|K2=j k");
  CHECK_EQ(values({"H = h", "H[config=Debug] = $H d",
                   "H[config=Release] = $H r"}),
           "H=h r");
  CHECK_EQ(values({"F = 1", "F = $F_x 2", "F_x = fx"}), "F=fx 2|F_x=fx");
}

TEST("a reference to a setting being expanded without a value below") {
  // $NAME stays as it is, $(NAME) and ${NAME} are empty.
  CHECK_EQ(values({"S = $S s"}), "S=$S s");
  CHECK_EQ(values({"N = $N"}), "N=$N");
  CHECK_EQ(values({"T = ${T} t"}), "T= t");
  CHECK_EQ(values({"U = $(U) u"}), "U= u");
  CHECK_EQ(values({"G = $G g0", "G = $(inherited) g1"}), "G=$G g0 g1");
  CHECK_EQ(values({"E = $(E)", "R = $(E)r", "E2 = $E", "R2 = $(E2)r"}),
           "E=|E2=|R=r|R2=r");
  CHECK_EQ(values({"S2 = $S2 s", "R5 = $(S2)"}), "R5=$S2 s|S2=$S2 s");
}

TEST("cycles through several settings use the value below") {
  // The innermost assignment of the setting on the stack counts.
  CHECK_EQ(values({"D = $E d", "E = $D e"}), "D=$D e d|E=$E d e");
  CHECK_EQ(values({"V1 = $V2", "V2 = $V1 v2", "V1 = $V1 top"}),
           "V1=$V1 v2 top|V2=$V2 top v2");
  CHECK_EQ(values({"G2 = $(G3) x", "G3 = $(G2) y", "R3 = $(G2)r"}),
           "G2= y x|G3= x y|R3= y xr");
  CHECK_EQ(values({"G2 = ${G3} x", "G3 = ${G2} y", "R3 = ${G2}r"}),
           "G2= y x|G3= x y|R3= y xr");
  CHECK_EQ(values({"X = $(Y) x0", "Y = $(X) y", "X = $(inherited) top",
                   "R = $(X)r"}),
           "R= y x0 topr|X= y x0 top|Y= x0 top y");
  CHECK_EQ(values({"A = a", "A = $(B) a1", "B = $(A) b", "R = $(B)r"}),
           "A=a b a1|B= a1 b|R= a1 br");
  CHECK_EQ(values({"G2 = $(G3)", "G3 = $(G2)", "R3 = $(G2)r",
                   "G4 = $(G4) self", "R4 = $(G4)r"}),
           "G2=|G3=|G4= self|R3=r|R4= selfr");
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
  CHECK_EQ(join(table.getWarnings()), "");
}

TEST("$(inherited) many times in settings that refer to themselves") {
  // Found by fuzzing: each assignment uses the one below three times, and
  // its own name makes the values depend on the stack, so they are not
  // cached. Measured: Apple's xcodebuild needs 33 s for 15 levels; with 10
  // levels, P is empty and R = $(P)r is "r".
  settings::Table table;

  for (int i = 0; i < 40; ++i)
    table.push("P", "$(inherited)$(inherited)$(P)");

  table.push("Q", "q");
  CHECK_EQ(table.get("P"), "");
  CHECK_EQ(table.get("Q"), "q");
  CHECK_EQ(join(table.getWarnings()), "the value of P needs too many steps");
  CHECK_EQ(join(table.getNames()), "Q");
  CHECK_EQ(values({"P = $(inherited)$(inherited)$(P)",
                   "P = $(inherited)$(inherited)$(P)",
                   "P = $(inherited)$(inherited)$(P)", "R = $(P)r",
                   "R2 = $P r2"}),
           "P=|R=r|R2= r2");
}

TEST("a value that depends on the stack at many levels, to the step limit") {
  // Each level uses the one below three times, once through its own name,
  // so no level is cached. A level costs one step, and one more for each
  // KiB of its value: 10 levels take (3^11 - 1) / 2 = 88573 steps plus 222
  // for the values of 3^7 "a" and more, and give 3^10 "a". With 11 levels
  // the steps run out at 100000; counting the steps in the same order
  // (depth first, left to right) gives the 66506 "a" before.
  for (int levels = 10; levels <= 11; ++levels) {
    settings::Table table;
    table.push("X", "a");

    for (int i = 0; i < levels; ++i)
      table.push("X", "$(inherited)$(inherited)$(X)");

    table.push("Y", "y");
    const std::string expected(levels == 10 ? 59049 : 66506, 'a');
    CHECK_EQ(table.get("X"), expected);
    // A new expansion counts its steps from 0 again.
    CHECK_EQ(table.expand("$(X)"), expected);
    CHECK_EQ(join(table.getNames()), levels == 10 ? "X|Y" : "Y");
    CHECK_EQ(join(table.getWarnings()),
             levels == 10 ? "" : "the value of X needs too many steps");
  }
}

TEST("long values count one step more for each KiB") {
  // Each $(L:suffix) is one step, 64 for the 64 KiB value of L (the cache
  // hit, or the first evaluation), and 64 for the input of the modifier.
  // With M itself, 775 references take 1 + 775 * 129 = 99976 steps, and the
  // 776th passes the limit of 100000.
  const std::string long64k(65536, 'a');

  for (int references = 775; references <= 776; ++references) {
    settings::Table table;
    table.push("L", long64k);
    std::string m;

    for (int i = 0; i < references; ++i)
      m += "$(L:suffix)m";

    table.push("M", m);
    CHECK_EQ(table.get("M"), std::string(references, 'm'));
    CHECK_EQ(join(table.getNames()), references == 775 ? "L|M" : "L");
    CHECK_EQ(join(table.getWarnings()),
             references == 775 ? "" : "the value of L needs too many steps");
  }
}

TEST("values shorter than 1 KiB count one step as before") {
  // 33334 references to a value of 1023 bytes take 33335 steps. With one
  // byte more, a reference costs 3 steps (the step, the copy of the value
  // and the pass of the modifier over it), 100003 in all.
  for (size_t length = 1023; length <= 1024; ++length) {
    settings::Table table;
    table.push("L", std::string(length, 'a'));
    std::string m;

    for (int i = 0; i < 33334; ++i)
      m += "$(L:suffix)";

    table.push("M", m + "m");
    CHECK_EQ(table.get("M"), "m");
    CHECK_EQ(join(table.getNames()), length == 1023 ? "L|M" : "L");
    CHECK_EQ(join(table.getWarnings()),
             length == 1023 ? "" : "the value of L needs too many steps");
  }
}

TEST("settings evaluated again too often in one expansion") {
  // A and B refer to each other and to the levels below, so the levels are
  // evaluated again in many contexts. With 4 levels each, 50 evaluations
  // again are enough. With 5, the limit is reached before the steps run
  // out: as with the step limit, the evaluations past it are empty, and A
  // and B are reported and not listed.
  for (int levels = 4; levels <= 5; ++levels) {
    settings::Table table;

    for (int i = 1; i <= levels; ++i) {
      table.push("A", "$(inherited) $(B) a" + std::to_string(i));
      table.push("B", "$(inherited) $(A) b" + std::to_string(i));
    }

    table.push("Q", "q");
    const std::string a = table.get("A");
    CHECK_EQ(a.substr(a.size() - 3), " a" + std::to_string(levels));
    CHECK_EQ(table.expand("$(A)"), a);
    CHECK_EQ(table.get("Q"), "q");
    CHECK_EQ(join(table.getNames()), levels == 4 ? "A|B|Q" : "Q");
    CHECK_EQ(join(table.getWarnings()),
             levels == 4 ? ""
                         : "the value of A needs too many evaluations|"
                           "the value of B needs too many evaluations");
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

TEST("arguments of modifiers") {
  settings::Table table;
  table.push("URL", "http://x/y");
  // A colon in the value of a reference is part of the argument.
  CHECK_EQ(table.expand("$(Z:default=$(URL):upper)"), "HTTP://X/Y");
  // Measured: an argument that the modifier does not take ends the value.
  CHECK_EQ(table.expand("1 $(URL:upper=x) 2"), "1 ");
  CHECK_EQ(table.expand("1 $(URL:nonsense=) 2"), "1 ");
  CHECK_EQ(table.expand("1 $(URL::=x:file) 2"), "1 y 2");
  // Measured: other characters than those of a name disable a modifier, and
  // references are not expanded in them.
  CHECK_EQ(table.expand("$(URL:file )$(URL:/x=y:file)"), "http://x/yy");
  table.push("OP", "file");
  CHECK_EQ(table.expand("$(URL:$(OP):file)"), "http://x/y:file)");
}

TEST("modifiers of empty values") {
  // Measured: they have no effect on a reference without a value, but on an
  // empty result of default or another modifier.
  settings::Table table;
  table.push("E", "");
  table.push("N", "x");
  CHECK_EQ(table.expand("[$(E:dir)$(Z:not)$(E:base=n)$(Z:suffix=n)]"), "[]");
  CHECK_EQ(table.expand("$(Z:default=:dir) $(E:default=:not) $(N:suffix:dir) "
                        "$(Z:default=:base=n) $(Z:default=:suffix=n)"),
           "./ YES ./ n. .n");
}

TEST("identifier modifiers") {
  CHECK_EQ(modified("identifier", "Hello World-2.0"), "Hello_World_2_0");
  CHECK_EQ(modified("identifier", "9lives"), "_lives");
  CHECK_EQ(modified("identifier", "\xc3\xa4x"), "_x");
  CHECK_EQ(modified("identifier", "\xc3\xa4" "1"), "_1");
  CHECK_EQ(modified("c99extidentifier", "Hello World"), "Hello_World");
  CHECK_EQ(modified("c99extidentifier", "\xc3\xa4x"), "\xc3\xa4x");
  // Measured: a/b/c.tar.gz gives a-b-c-tar-gz.
  CHECK_EQ(modified("rfc1034identifier", "a/b/c.tar.gz"), "a-b-c-tar-gz");
  CHECK_EQ(modified("rfc1034identifier", "Hello World_2.0"),
           "Hello-World-2-0");
  CHECK_EQ(modified("rfc1034identifier", "\xc3\xa4x"), "-x");
  CHECK_EQ(modified("rfc1034identifier", "1a"), "-a");
}

TEST("path modifiers") {
  CHECK_EQ(modified("base", "a/b/c.tar.gz"), "c.tar");
  CHECK_EQ(modified("file", "a/b/c.tar.gz"), "c.tar.gz");
  // Measured: the slash stays.
  CHECK_EQ(modified("dir", "a/b/c.tar.gz"), "a/b/");
  CHECK_EQ(modified("suffix", "a/b/c.tar.gz"), ".gz");
  CHECK_EQ(modified("suffix", "a/b.d/c"), "");
  CHECK_EQ(modified("suffix", ".profile"), ".profile");
  CHECK_EQ(modified("base", ".profile"), "");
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
  CHECK_EQ(modified("standardizepath", "a/./../b/"), "a/../b");
  CHECK_EQ(modified("standardizepath", "/../a"), "/a");
  CHECK_EQ(modified("standardizepath", "./"), "");
  CHECK_EQ(modified("standardizepath", "."), ".");
  CHECK_EQ(modified("standardizepath", ""), "");
  // Measured: the value /a/b/c/d with relativeto=/a/b gives ../..
  CHECK_EQ(modified("relativeto=/a/b", "/a/b/c/d"), "../..");
  CHECK_EQ(modified("relativeto=/a/b/c", "/a/b/x"), "../c");
  CHECK_EQ(modified("relativeto=/a/b", "/a/b"), ".");
  CHECK_EQ(modified("relativeto=/a/b/c/d", "/a/b"), "c/d");
  CHECK_EQ(modified("relativeto=a/b", "/a/b"), "/a/b");
  CHECK_EQ(modified("relativeto=/a/b", "x"), "x");
}

TEST("modifiers that replace a part of a path") {
  // Measured with -showBuildSettings.
  static const struct {
    const char *path;
    const char *base; // the results of base=n, dir=n, file=n and suffix=n
    const char *dir;
    const char *file;
    const char *suffix;
  } Paths[] = {
      {"a/b/c.tar.gz", "a/b/n.gz", "n/c.tar.gz", "a/b/n", "a/b/c.tar.n"},
      {"file", "n.", "n/file", "n", "file.n"},
      {"a/b/", "a/b/n.", "n", "a/b/n", "a/b/.n"},
      {"/", "/n.", "n", "/n", "/.n"},
      {".x", "n.x", "n/.x", "n", ".n"},
      {"a//b.c", "a/n.c", "n/b.c", "a/n", "a//b.n"},
  };

  for (const auto &path : Paths) {
    ut::Context context(path.path);
    CHECK_EQ(modified("base=n", path.path), path.base);
    CHECK_EQ(modified("dir=n", path.path), path.dir);
    CHECK_EQ(modified("file=n", path.path), path.file);
    CHECK_EQ(modified("suffix=n", path.path), path.suffix);
  }

  CHECK_EQ(modified("base=", "a/b/c.tar.gz"), "a/b.gz");
  CHECK_EQ(modified("dir=", "a/b/c.tar.gz"), "c.tar.gz");
  CHECK_EQ(modified("dir=/n/", "a/b/c.tar.gz"), "/n/c.tar.gz");
  CHECK_EQ(modified("file=", "a/b/c.tar.gz"), "a/b");
  CHECK_EQ(modified("file=/x", "a/b/c.tar.gz"), "/x");
  CHECK_EQ(modified("suffix=.a.b", "a/c"), "a/c.b");
  CHECK_EQ(modified("suffix=", "a/c.d"), "a/c.");
}

TEST("other modifiers") {
  CHECK_EQ(modified("quote", "a \"b\" c\\d 'e'"),
           "a\\ \\\"b\\\"\\ c\\\\d\\ \\'e\\'");
  CHECK_EQ(modified("default=x", ""), "x");
  CHECK_EQ(modified("default=x", "y"), "y");
  CHECK_EQ(modified("default=", ""), "");
  CHECK_EQ(modified("not", "YES"), "NO");
  CHECK_EQ(modified("not", "NO"), "YES");
  CHECK_EQ(modified("not", "1"), "YES");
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

TEST("an escaped value expands to the text") {
  for (const std::string text :
       {"/a/$NAME/$(NAME)/${NAME}/$[NAME]", "$", "a$$b", "a\\$b", "a\\\\$b",
        "a b"}) {
    ut::Context context(text);
    settings::Table table;
    table.push("NAME", "x");
    table.push("PATH_OF_PROJECT", settings::escapeValue(text));
    CHECK_EQ(table.get("PATH_OF_PROJECT"), text);
  }
}

TEST("a path setting is not split in a list") {
  settings::Table table;
  table.push("SRCROOT", settings::escapeValue("/a b/it's $(x)"));
  table.push("NAME", "c d");
  table.push("MINE", "$(SRCROOT)/in $(NAME)");
  table.push("LIST", "$(MINE) '$(SRCROOT)' e\\ f");
  const std::vector<std::string> items = {"/a b/it's $(x)/in", "c", "d",
                                          "/a b/it's $(x)", "e f"};
  CHECK(table.getList("LIST") == items);
  CHECK(table.expandList("$(LIST)") == items);
  // The value itself is not changed.
  CHECK_EQ(table.get("MINE"), "/a b/it's $(x)/in c d");

  table.push("LIST", "$(SRCROOT)");
  CHECK_EQ(table.getList("LIST").size(), 1u);
}
