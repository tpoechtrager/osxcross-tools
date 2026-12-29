/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

// The commands of -c, their paths and words. Expected values are those of
// PlistBuddy of macOS 27 (measured with inputs like these), except where
// Apple's tool crashes or loses data.

#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "harness/run.h"
#include "test-framework/test.h"

using harness::path;
using harness::read;
using harness::Run;
using harness::runCommands;
using harness::runTool;
using harness::wrap;
using harness::write;

namespace {

const std::string Sample = wrap("<dict>\n"
                                "<key>s</key><string>v</string>\n"
                                "<key>a</key><array><string>x</string>"
                                "<string>y</string></array>\n"
                                "<key>d</key><dict><key>k</key>"
                                "<integer>1</integer></dict>\n"
                                "</dict>\n");

// The output of Print after 'command', or the messages.
std::string printed(const std::string &command,
                    const std::string &entry = std::string()) {
  const Run run = runCommands({command, "Print " + entry}, Sample);
  return run.out + run.err;
}

void checkMessage(const std::string &command, const std::string &message) {
  const Run run = runCommands({command}, Sample);
  CHECK_EQ(run.status, 1);
  CHECK_EQ(run.out + run.err, message);
}

} // unnamed namespace

TEST("PlistBuddy: Print") {
  CHECK_EQ(runCommands({"Print"}, Sample).out,
           "Dict {\n    s = v\n    a = Array {\n        x\n        y\n"
           "    }\n    d = Dict {\n        k = 1\n    }\n}\n");
  CHECK_EQ(runCommands({"Print"}, Sample).file, Sample);

  for (const char *command :
       {"Print :s", "print s", "PRINT ::s", "ls :s", "Print :s:",
        "Print\t:s", "Print:s"})
    CHECK_EQ(runCommands({command}, Sample).out, "v\n");

  CHECK_EQ(runCommands({"Print :a:1x"}, Sample).out, "y\n");
  CHECK_EQ(runCommands({"Print :a:q"}, Sample).out, "x\n");
  CHECK_EQ(runCommands({"Printd:k"}, Sample).out, "1\n");
  checkMessage("Print :a:-1", "Print: Entry, \":a:-1\", Does Not Exist\n");
  checkMessage("Print :s:x", "Print: Entry, \":s:x\", Does Not Exist\n");
}

TEST("PlistBuddy: Add") {
  CHECK_EQ(printed("Add :n string  two  words ", ":n"), "two  words \n");
  CHECK_EQ(printed("Add :a: string z", ":a:2"), "z\n");
  CHECK_EQ(printed("Add :a:9 string z", ":a:2"), "z\n");
  CHECK_EQ(printed("Add :a:0 string z", ":a:0"), "z\n");
  CHECK_EQ(printed("Add :p:q:r bool yes", ":p:q"), "Dict {\n    r = true\n}\n");
  CHECK_EQ(printed("Add :d: string z", ":d"),
           "Dict {\n    k = 1\n     = z\n}\n");
  CHECK_EQ(printed("Add : dict", ":"),
           printed("Add \"\":\"\" dict", ":"));

  checkMessage("Add :s string z", "Add: \":s\" Entry Already Exists\n");
  checkMessage("Add :s:x string z",
               "Add: Can't Add Entry, \":s:x\", to Parent\n");
  checkMessage("Add :a:-1 string z",
               "Add: Can't Add Entry, \":a:-1\", to Parent\n");
  checkMessage("Add :a:99999999999999999999 string z",
               "Add: Can't Add Entry, \":a:99999999999999999999\", to "
               "Parent\n");
}

TEST("PlistBuddy: Set, Copy and Delete") {
  CHECK_EQ(printed("Set :s new value", ":s"), "new value\n");
  CHECK_EQ(printed("Set :s", ":s"), "\n");
  CHECK_EQ(printed("Copy :s :a:", ":a:2"), "v\n");
  CHECK_EQ(printed("cp :d :d:e", ":d:e:k"), "1\n");
  CHECK_EQ(printed("Delete :a:0", ":a"), "Array {\n    y\n}\n");
  // A colon at the end names the first element of an array.
  CHECK_EQ(printed("rm :a:", ":a"), "Array {\n    y\n}\n");
  CHECK_EQ(printed("Remove :d:", ":d"), "Dict {\n    k = 1\n}\n");
  CHECK_EQ(runCommands({"Delete :"}, Sample).out,
           "Working Container has become Invalid.  Setting to :\n");

  checkMessage("Set :zz 1", "Set: Entry, \":zz\", Does Not Exist\n");
  checkMessage("Set :d 1", "Set: Cannot Perform Set On Containers\n");
  checkMessage("Set :s: 1", "Set: Internal Error Occurred\n");
  checkMessage("Copy :s :d", "Copy: \":d\" Entry Already Exists\n");
  checkMessage("Copy :zz :n", "Copy: Entry, \":zz\", Does Not Exist\n");
  checkMessage("Delete :zz", "Delete: Entry, \":zz\", Does Not Exist\n");
}

TEST("PlistBuddy: quotes and backslashes") {
  const auto key = [](const std::string &word) {
    const Run run =
        runCommands({"Add " + word + " string v", "Print"}, wrap("<dict/>\n"));
    const size_t start = run.out.find("    ") + 4;
    return run.out.substr(start, run.out.rfind(" = v\n") - start);
  };

  CHECK_EQ(key("\"a b\""), "a b");
  CHECK_EQ(key("'a b'"), "a b");
  CHECK_EQ(key("a\" \"b"), "a b");
  CHECK_EQ(key("a\\ b"), "a b");
  CHECK_EQ(key("a\\:b"), "a:b");
  CHECK_EQ(key("a\\\\b"), "a\\b");
  CHECK_EQ(key("a\\\"b"), "a\"b");
  CHECK_EQ(key("'\"q\"'"), "q");
  CHECK_EQ(key("\"a:b\""), "a = Dict {\n        b");
  CHECK_EQ(printed("Set :s a \"b c\" d\\ne\\tf\\x", ":s"), "a b c d\ne\tfx\n");

  for (const char *command : {"Print a\"b", "Print 'a\"b'", "Print \"a b"}) {
    const Run run = runCommands({command, "Print"}, Sample);
    CHECK_EQ(run.status, 1);
    CHECK_EQ(run.out, "Parse Error: Unclosed Quotes\n");
  }

  checkMessage("Add :n'x string v",
               "Parse Error: Unclosed Quotes\n"
               "Entry Required for Add Command\n");
  checkMessage("Set :s it's", "Parse Error: Unclosed Quotes\n"
                              "Value Required for Set Command\n");
}

TEST("PlistBuddy: which commands run and are saved") {
  // A failed command: the others run and are saved.
  Run run = runCommands({"Set :s 2", "Delete :zz", "Print :s"}, Sample);
  CHECK_EQ(run.status, 1);
  CHECK_EQ(run.out, "2\n");
  CHECK(run.file.find("<string>2</string>") != std::string::npos);

  // Exit does not end -c.
  run = runCommands({"Exit", "Set :s 2", "Quit"}, Sample);
  CHECK_EQ(run.status, 0);
  CHECK(run.file.find("<string>2</string>") != std::string::npos);

  // What is not understood ends the run, and nothing is saved.
  for (const char *command : {"Frob", "   Print", "Pri", "", "Add :n int 1",
                              "Add :n", "Add \"\" string v"}) {
    run = runCommands({"Set :s 2", command, "Print"}, Sample);
    CHECK_EQ(run.status, 1);
    CHECK(run.out.find("Dict") == std::string::npos);
    CHECK_EQ(run.file, Sample);
  }

  run = runCommands({"Set :s 2", "Save", "Set :s 3", "Revert", "Print :s"},
                    Sample);
  CHECK_EQ(run.out, "Saving...\nReverting to last saved state...\n2\n");
  CHECK(run.file.find("<string>2</string>") != std::string::npos);
}

TEST("PlistBuddy: Clear") {
  Run run = runCommands({"Clear array", "Add : string v"}, Sample);
  CHECK_EQ(run.out, "Initializing Plist...\n");
  CHECK_EQ(run.file, wrap("<array>\n\t<string>v</string>\n</array>\n"));

  run = runCommands({"Clear frob", "Print"}, Sample);
  CHECK_EQ(run.status, 0);
  CHECK_EQ(run.out,
           "Unrecognized Type: frob\nInitializing Plist...\nDict {\n}\n");

  // There is no date without a value: the file stays.
  run = runCommands({"Clear date", "Print"}, Sample);
  CHECK_EQ(run.status, 1);
  CHECK_EQ(run.out, "Initializing Plist...\nUnrecognized Date Format\n");
  CHECK_EQ(run.file, Sample);
}

TEST("PlistBuddy: Merge") {
  const std::string other =
      write("other.plist", wrap("<dict><key>s</key><string>o</string>"
                                "<key>n</key><integer>2</integer></dict>\n"));
  const std::string array =
      write("array.plist", wrap("<array><string>z</string></array>\n"));

  Run run = runCommands({"Merge " + other, "Print :n", "Print :s"}, Sample);
  CHECK_EQ(run.out, "Duplicate Entry Was Skipped: s\n2\nv\n");

  CHECK_EQ(printed("Merge " + array + " :a", ":a:2"), "z\n");
  checkMessage("Merge " + array, "Merge: Can't Add array Entries to dict\n");
  checkMessage("Merge " + other + " :a",
               "Merge: Can't Add dict Entries to array\n");
  checkMessage("Merge " + other + " :s",
               "Merge: Specified Entry Must Be a Container\n");
  checkMessage("Merge " + other + " :zz",
               "Merge: \":zz\" Entry Does Not Exist\n");
  checkMessage("Merge " + path("no"),
               "Error Opening File: " + path("no") +
                   " [No such file or directory]\n"
                   "Merge: Error Reading File: " +
                   path("no") + "\n");
}

TEST("PlistBuddy: Import") {
  const std::string text = write("text", std::string("12\0x", 4));
  CHECK_EQ(printed("Import :n " + text, ":n"), std::string("12\0x\n", 5));
  // An existing entry keeps its type and takes the content up to a zero byte.
  CHECK_EQ(printed("Import :s " + text, ":s"), "12\n");
  CHECK_EQ(printed("Import :d:k " + text, ":d:k"), "12\n");
  checkMessage("Import :d " + text,
               "Import: Specified Entry Must Not Be a Container\n");
}

TEST("PlistBuddy: arguments and files") {
  CHECK_EQ(runTool({}).status, 1);
  CHECK_EQ(runTool({}).out.find("Usage: PlistBuddy"), 0u);
  CHECK_EQ(runTool({"-c"}).status, 1);
  CHECK_EQ(runTool({"-h"}).status, 1);
  CHECK_EQ(runTool({"-h"}).out.find("Commands:\n"), 0u);

  const std::string missing = path("new.plist");
  const std::string notice =
      "File Doesn't Exist, Will Create: " + missing + "\n";
  CHECK_EQ(runTool({"-c", "Print", missing}).out, notice + "Dict {\n}\n");
  CHECK(access(missing.c_str(), F_OK) != 0);
  CHECK_EQ(runTool({missing, "-c", "Add :k string v"}).out, notice);
  CHECK_EQ(read(missing), wrap("<dict>\n\t<key>k</key>\n\t<string>v</string>\n"
                               "</dict>\n"));

  CHECK_EQ(runTool({missing, missing}).out, "Invalid Arguments\n\n");

  const std::string bad = write("bad.plist", "{\"a\":1}");
  const harness::Result result = runTool({"-c", "Print", bad});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "Error Reading File: " + bad + "\n");
  CHECK(!result.err.empty());

  CHECK_EQ(runTool({"-x", "-c", "Print :a", write("x", "{a=b;}")}).out,
           wrap("<string>b</string>\n"));
}

TEST("PlistBuddy: files that cannot be read or written") {
  if (!getuid())
    SKIP("root reads every file");

  const std::string file = write("f", Sample);
  REQUIRE(chmod(file.c_str(), 0200) == 0);
  harness::Result result = runTool({"-c", "Add :new string v", file});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "Error Reading File: " + file + "\n");
  CHECK_EQ(result.err, "Error Opening File: " + file +
                           " [Permission denied]\n");
  REQUIRE(chmod(file.c_str(), 0400) == 0);
  result = runTool({"-c", "Add :new string v", file});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "Error Opening Destination: " + file +
                           " [Permission denied]\n");
  CHECK_EQ(read(file), Sample);

  result = runTool({"-c", "Save", path("no/f")});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "Error Opening Destination: " + path("no/f") +
                           " [No such file or directory]\n");
}
