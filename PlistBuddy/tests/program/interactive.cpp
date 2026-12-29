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

// Interactive mode and -l. Expected values are those of PlistBuddy of macOS 27
// (measured with inputs like these), except for files that cannot be written.

#include <string>

#include <sys/stat.h>
#include <unistd.h>

#include "harness/run.h"
#include "test-framework/test.h"

using harness::path;
using harness::read;
using harness::Result;
using harness::runTool;
using harness::wrap;
using harness::write;

namespace {

const std::string Sample = wrap("<dict>\n\t<key>s</key>\n\t<string>v</string>\n"
                                "</dict>\n");
const std::string Changed =
    wrap("<dict>\n\t<key>s</key>\n\t<string>n</string>\n</dict>\n");

struct Session {
  Result result;
  std::string file;
};

Session interact(const std::string &input) {
  const std::string file = write("list.plist", Sample);
  Session session;
  session.result = runTool({file}, input);
  session.file = read(file);
  return session;
}

std::string prompts(size_t count) {
  std::string text;

  while (count--)
    text += "Command: ";

  return text;
}

} // unnamed namespace

TEST("PlistBuddy: only Save saves") {
  for (const char *input : {"Set :s n\nExit\n", "Set :s n\nQuit\nSave\n",
                            "Set :s n\n"}) {
    const Session session = interact(input);
    CHECK_EQ(session.result.status, 0);
    CHECK_EQ(session.result.out, prompts(2));
    CHECK_EQ(session.file, Sample);
  }

  Session session = interact("Set :s n\nSave\n");
  CHECK_EQ(session.result.status, 0);
  CHECK_EQ(session.result.out, "Command: Command: Saving...\nCommand: ");
  CHECK_EQ(session.file, Changed);

  session = interact("Set :s n\nRevert\nPrint :s\n");
  CHECK_EQ(session.result.out, "Command: Command: Reverting to last saved "
                               "state...\nCommand: v\nCommand: ");
}

TEST("PlistBuddy: lines of the input") {
  // The last line needs its newline.
  Session session = interact("Print :s");
  CHECK_EQ(session.result.out, "Command: ");

  session = interact("\n\nPrint :s\n");
  CHECK_EQ(session.result.out, "Command: Command: Command: v\nCommand: ");

  session = interact("   Print :s\n");
  CHECK_EQ(session.result.status, 0);
  CHECK_EQ(session.result.out, "Command: Unrecognized Command\nCommand: ");

  session = interact("Print :s\r\n");
  CHECK_EQ(session.result.status, 1);
  CHECK_EQ(session.result.err, "Print: Entry, \":s\r\", Does Not Exist\n");

  const std::string value(2000, 'x');
  session = interact("Add :l string " + value + "\nPrint :l\n");
  CHECK_EQ(session.result.out, "Command: Command: " + value + "\nCommand: ");
}

TEST("PlistBuddy: exit status of interactive mode") {
  // What is not understood does not count, unlike with -c.
  Session session = interact("Frob\nAdd :n frob x\nAdd :n integer x\nAdd :n\n"
                             "Set :s it's\nPrint :s\n");
  CHECK_EQ(session.result.status, 0);
  CHECK_EQ(session.result.out,
           "Command: Unrecognized Command\n"
           "Command: Unrecognized Type: frob\n"
           "Command: Unrecognized Integer Format\n"
           "Command: Unrecognized Type: \n"
           "Command: Parse Error: Unclosed Quotes\n"
           "Value Required for Set Command\n"
           "Command: v\nCommand: ");

  session = interact("Delete :zz\nPrint :s\n");
  CHECK_EQ(session.result.status, 1);
  CHECK_EQ(session.result.out, "Command: Command: v\nCommand: ");
  CHECK_EQ(session.result.err, "Delete: Entry, \":zz\", Does Not Exist\n");
}

TEST("PlistBuddy: a missing file in interactive mode") {
  const std::string file = path("new.plist");
  const std::string notice = "File Doesn't Exist, Will Create: " + file + "\n";

  CHECK_EQ(runTool({file}, "Add :a string b\n").out, notice + prompts(2));
  CHECK_EQ(runTool({file}, "Add :a string b\nRevert\nPrint\n").out,
           notice + "Command: Command: Reverting to last saved state...\n" +
               notice + "Command: Dict {\n}\nCommand: ");
  CHECK(access(file.c_str(), F_OK) != 0);
  CHECK_EQ(runTool({file}, "Save\n").status, 0);
  CHECK_EQ(read(file), wrap("<dict/>\n"));
}

TEST("PlistBuddy: Save that fails") {
  if (!getuid())
    SKIP("root writes every file");

  const std::string file = write("f", Sample);
  REQUIRE(chmod(file.c_str(), 0400) == 0);
  const Result result = runTool({file}, "Set :s n\nSave\n");
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "Error Opening Destination: " + file + " [Permission denied]\n");
}

TEST("PlistBuddy: -l") {
  const std::string file = write("f.plist", Sample);
  const std::string link = path("link");
  const std::string directory = path("dir");
  REQUIRE(symlink("f.plist", link.c_str()) == 0);
  REQUIRE(symlink(".", directory.c_str()) == 0);

  // The temporary directory may be behind a link itself.
  REQUIRE(chdir(path("").c_str()) == 0);

  for (const char *name : {"link", "dir/f.plist"}) {
    const Result result = runTool({"-l", "-c", "Set :s n", name});
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.out, std::string("Error Reading File: ") + name + "\n");
    CHECK_EQ(result.err, std::string("Error Opening File: ") + name +
                             " [Too many levels of symbolic links]\n");
  }

  CHECK_EQ(read(file), Sample);
  CHECK_EQ(runTool({"-l", "-c", "Set :s n", "f.plist"}).status, 0);
  CHECK_EQ(runTool({"-c", "Set :s v", "link"}).status, 0);
  CHECK_EQ(read(file), Sample);
}
