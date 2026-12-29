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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstring>

#include "harness/run.h"
#include "test-framework/test.h"

using harness::Sandbox;

TEST("a file is copied to a new path, a directory or over a file") {
  Sandbox sandbox;
  harness::write("src", "new", 0640);
  harness::setTime("src", 1000000000, 123456789);
  harness::write("old", "old");
  harness::makeHardLink("old", "other");
  harness::makeDirectory("dir");

  harness::succeed({"src", "a/b/out"});
  CHECK_EQ(harness::read("a/b/out"), "new");
  CHECK_EQ(harness::modeOf("a/b/out"), 0640u);
  CHECK_EQ(harness::timeOf("a/b/out"), "1000000000.123456789");

  harness::succeed({"src", "dir"});
  CHECK_EQ(harness::read("dir/src"), "new");

  // Over a file: the other name of the old one keeps it.
  harness::succeed({"src", "old"});
  CHECK_EQ(harness::read("old"), "new");
  CHECK_EQ(harness::read("other"), "old");

  // A missing destination with a slash is a directory.
  harness::succeed({"src", "made/"});
  CHECK_EQ(harness::read("made/src"), "new");
}

TEST("links at the destination of a file") {
  Sandbox sandbox;
  harness::write("src", "new");
  harness::write("victim", "old");
  harness::makeDirectory("dir");
  harness::makeLink("victim", "to-file");
  harness::makeLink("dir", "to-dir");
  harness::makeLink("missing", "dangling");

  harness::succeed({"src", "to-file"});
  harness::succeed({"src", "to-dir"});
  harness::succeed({"src", "dangling"});
  CHECK_EQ(harness::linkTarget("to-file"), "");
  CHECK_EQ(harness::read("victim"), "old");
  CHECK_EQ(harness::read("dir/src"), "new");
  CHECK_EQ(harness::read("dangling"), "new");
  CHECK(!harness::exists("missing"));
}

TEST("a directory is merged into the destination") {
  Sandbox sandbox;
  harness::write("src/a", "1");
  harness::write("src/sub/b", "2");
  harness::write("src/.hidden", "h");
  harness::write("src/._a", "x");
  harness::write("src/.nfs1234", "n");
  harness::write("src/sub/.afpDeleted1", "n");
  harness::write("src/exe", "e", 04751);
  harness::makeLink("../a", "src/sub/rel");
  harness::makeLink("/nowhere", "src/abs");
  harness::makeHardLink("src/a", "src/sub/hard");
  harness::setTime("src/sub", 1000000005, 5);
  REQUIRE(chmod("src/sub", 0700) == 0);
  harness::write("out/keep", "k");
  harness::write("out/a", "old");
  REQUIRE(chmod("out", 0711) == 0);
  harness::setTime("out", 1, 0);

  harness::succeed({"src", "out"});
  CHECK_EQ(harness::tree("out"), "._a .hidden a abs@ exe keep sub/ sub/b "
                                 "sub/hard sub/rel@");
  CHECK_EQ(harness::read("out/a"), "1");
  CHECK_EQ(harness::linkTarget("out/sub/rel"), "../a");
  CHECK_EQ(harness::linkTarget("out/abs"), "/nowhere");
  CHECK(harness::sameFile("out/a", "out/sub/hard"));
  CHECK(!harness::sameFile("out/a", "src/a"));
  // Without the special bits.
  CHECK_EQ(harness::modeOf("out/exe"), 0751u);
  CHECK_EQ(harness::modeOf("out/sub"), 0700u);
  CHECK_EQ(harness::timeOf("out/sub"), "1000000005.5");
  // A directory that was there keeps its mode.
  CHECK_EQ(harness::modeOf("out"), 0711u);
  // Copied again over the result.
  harness::succeed({"src", "out"});
  CHECK(harness::sameFile("out/a", "out/sub/hard"));
  CHECK_EQ(harness::tree("out"), "._a .hidden a abs@ exe keep sub/ sub/b "
                                 "sub/hard sub/rel@");
}

TEST("a new destination directory gets the mode and time of the source") {
  Sandbox sandbox;
  harness::write("src/a", "1");
  harness::setTime("src", 1000000007, 0);
  REQUIRE(chmod("src", 0750) == 0);
  harness::succeed({"src/", "x/y/"});
  CHECK_EQ(harness::modeOf("x/y"), 0750u);
  CHECK_EQ(harness::timeOf("x/y"), "1000000007.0");
}

TEST("a link given as the source is followed") {
  Sandbox sandbox;
  harness::write("real/a", "1");
  harness::makeLink("real", "link");
  harness::makeLink("real/a", "file");
  harness::succeed({"link", "out"});
  CHECK_EQ(harness::tree("out"), "a");
  harness::succeed({"file", "copy"});
  CHECK_EQ(harness::linkTarget("copy"), "");
  CHECK_EQ(harness::read("copy"), "1");
}

// Nothing is written through a link that is inside of the destination.
TEST("links inside of the destination are not followed") {
  Sandbox sandbox;
  harness::write("src/d/f", "new");
  harness::write("src/g", "new");
  harness::write("outside/f", "sentinel");
  harness::write("outside/g", "sentinel");
  harness::makeDirectory("out");
  harness::makeLink("../outside", "out/d");
  harness::makeLink("../outside/g", "out/g");

  harness::fail({"src", "out"}, "ditto: ./out/d: Not a directory\n");
  CHECK_EQ(harness::read("outside/f"), "sentinel");
  CHECK_EQ(harness::read("outside/g"), "sentinel");
  CHECK_EQ(harness::tree("outside"), "f g");
  CHECK_EQ(harness::read("out/g"), "new");
  CHECK_EQ(harness::linkTarget("out/d"), "../outside");
}

TEST("a directory and a file do not replace each other") {
  Sandbox sandbox;
  harness::write("src/f", "1");
  harness::write("src/sub/g", "2");
  harness::write("out/f/keep", "k");
  harness::write("out/sub", "s");
  harness::fail({"src", "out"}, "ditto: ./out/f: Is a directory\n"
                                "ditto: ./out/sub: Not a directory\n");
  CHECK_EQ(harness::tree("out"), "f/ f/keep sub");

  harness::write("file", "x");
  harness::fail({"src", "file"},
                "ditto: Can't copy directory ./src into a file file.\n");
  harness::makeLink("file", "to-file");
  harness::fail({"src", "to-file"},
                "ditto: Can't copy directory ./src into a file to-file.\n");
  harness::makeLink("missing", "dangling");
  harness::fail({"src", "dangling"}, "ditto: dangling: File exists\n");
  CHECK_EQ(harness::read("file"), "x");
  CHECK(!harness::exists("missing"));
}

TEST("the destination must not be the source or inside of it") {
  Sandbox sandbox;
  harness::write("src/a", "1");
  harness::makeLink("src", "alias");
  harness::fail({"src/a", "src/a"},
                "ditto: ./src/a and src/a are identical (not copied).\n");
  harness::fail({"src", "src"},
                "ditto: ./src and src are identical (not copied).\n");
  harness::fail({"src", "src/in/deeper"},
                "ditto: src/in/deeper: is inside of the source src (not "
                "copied)\n");
  harness::fail({"src", "alias/in"},
                "ditto: alias/in: is inside of the source src (not copied)\n");
  CHECK_EQ(harness::tree("src"), "a");
}

// The source is inside of the destination: what was not read yet is not
// replaced.
TEST("a copy does not replace its own source") {
  Sandbox sandbox;
  harness::write("out/src/a", "outer");
  harness::write("out/src/src/a", "inner");
  const harness::Result result = harness::run({"out/src", "out"});
  CHECK_EQ(result.status, 1);
  CHECK(result.err.find("is a source of this copy") != std::string::npos);
  CHECK_EQ(harness::read("out/src/a"), "outer");
  CHECK_EQ(harness::read("out/src/src/a"), "inner");
}

TEST("several sources, one of them missing") {
  Sandbox sandbox;
  harness::write("f1", "1");
  harness::write("f2", "2");
  harness::fail({"f1", "nope", "f2", "out"},
                "ditto: Cannot get the real path for source 'nope'\n");
  // Without a directory the last one wins.
  CHECK_EQ(harness::read("out"), "2");
  harness::write("s1/a", "a");
  harness::succeed({"s1", "f1", "dir"});
  CHECK_EQ(harness::tree("dir"), "a f1");
}

TEST("FIFOs are skipped, sockets are errors, the rest is copied") {
  Sandbox sandbox;
  harness::write("src/z", "z");
  REQUIRE(mkfifo("src/fifo", 0600) == 0);
  const int socketFile = socket(AF_UNIX, SOCK_STREAM, 0);
  REQUIRE(socketFile >= 0);
  struct sockaddr_un address;
  memset(&address, 0, sizeof(address));
  address.sun_family = AF_UNIX;
  strcpy(address.sun_path, "src/sock");
  REQUIRE(bind(socketFile, reinterpret_cast<struct sockaddr *>(&address),
               sizeof(address)) == 0);
  close(socketFile);

  harness::fail({"src", "out"},
                "ditto: ./src/./fifo: skipped a FIFO\n"
                "ditto: ./src/./sock: Operation not supported on socket\n");
  CHECK_EQ(harness::tree("out"), "z");
  const harness::Result result = harness::run({"src/fifo", "copy"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "ditto: ./src/fifo: skipped a FIFO\n");
  CHECK(!harness::exists("copy"));
}

// A failed copy leaves the old file and no temporary one.
TEST("unreadable sources") {
  if (geteuid() == 0)
    SKIP("root reads every file");

  Sandbox sandbox;
  harness::write("src/noread", "new", 0);
  harness::write("src/nodir/f", "f");
  harness::write("src/z", "z");
  harness::write("out/noread", "old");
  REQUIRE(chmod("src/nodir", 0) == 0);
  harness::fail({"src", "out"},
                "ditto: ./src/./nodir: Permission denied\n"
                "ditto: ./src/./noread: Permission denied\n");
  REQUIRE(chmod("src/nodir", 0755) == 0);
  CHECK_EQ(harness::read("out/noread"), "old");
  // A directory that cannot be read is created empty.
  CHECK_EQ(harness::tree("out"), "nodir/ noread z");
  CHECK_EQ(harness::modeOf("out/nodir"), 0700u);
}

TEST("a slash behind a file and a link to a file as the source") {
  Sandbox sandbox;
  harness::write("dir/f", "f");
  harness::makeLink("dir/f", "link");
  harness::makeDirectory("into");
  harness::succeed({"dir/f/", "out"});
  CHECK_EQ(harness::read("out"), "f");
  harness::succeed({"link", "into"});
  CHECK_EQ(harness::tree("into"), "f");
}

TEST("-v and -V") {
  Sandbox sandbox;
  harness::write("src/a", "12");
  harness::makeHardLink("src/a", "src/b");
  harness::makeLink("a", "src/c");
  CHECK_EQ(harness::run({"-v", "src", "one"}).err, "Copying src \n");
  CHECK_EQ(harness::run({"src", "two", "-vV"}).err,
           ">>> Copying src \n"
           "copying file ./a ... \n2 bytes for ./a\n"
           "copying file ./b ... \nhardlinked ./b\n"
           "copying symlink ./c ... \nlinked ./c\n");
  CHECK_EQ(harness::run({"-V", "src/a", "three"}).err,
           ">>> Copying src/a \ncopying file ./three ... \n"
           "2 bytes for ./three\n");
}

TEST("extended attributes and the options that drop them") {
  Sandbox sandbox;
  harness::write("src/f", "1");
  harness::makeDirectory("src/d");

  if (!harness::setAttribute("src/f", "user.a", "1"))
    SKIP("no extended attributes here");

  REQUIRE(harness::setAttribute("src/f", "com.apple.FinderInfo", "f"));
  REQUIRE(harness::setAttribute("src/f", "com.apple.quarantine", "q"));
  REQUIRE(harness::setAttribute("src/f", "com.apple.acl.text", "l"));
  REQUIRE(harness::setAttribute("src/f", "com.apple.other", "o"));
  REQUIRE(harness::setAttribute("src/d", "user.d", "2"));
  const std::string all = "com.apple.FinderInfo=f com.apple.acl.text=l "
                          "com.apple.other=o com.apple.quarantine=q user.a=1";

  struct {
    std::vector<std::string> options;
    std::string file, directory;
  } cases[] = {
      {{}, all, "user.d=2"},
      {{"--rsrc", "--norsrc"}, all, "user.d=2"},
      {{"--noextattr"},
       "com.apple.FinderInfo=f com.apple.acl.text=l com.apple.other=o "
       "com.apple.quarantine=q",
       ""},
      {{"--noextattr", "--noqtn"},
       "com.apple.FinderInfo=f com.apple.acl.text=l com.apple.other=o",
       ""},
      {{"--noqtn"}, all, "user.d=2"},
      {{"--noacl"},
       "com.apple.FinderInfo=f com.apple.other=o com.apple.quarantine=q "
       "user.a=1",
       "user.d=2"},
      {{"--norsrc"}, "", ""},
      {{"--norsrc", "--qtn"}, "com.apple.quarantine=q", ""},
  };
  int i = 0;

  for (const auto &test : cases) {
    const std::string out = "out" + std::to_string(i++);
    ut::Context context(out);
    std::vector<std::string> args = test.options;
    args.push_back("src");
    args.push_back(out);
    harness::succeed(args);
    CHECK_EQ(harness::attributes(out + "/f"), test.file);
    CHECK_EQ(harness::attributes(out + "/d"), test.directory);
  }
}

TEST("attributes of a read-only file") {
  Sandbox sandbox;
  harness::write("src", "1");

  if (!harness::setAttribute("src", "user.a", "1"))
    SKIP("no extended attributes here");

  REQUIRE(chmod("src", 0444) == 0);
  harness::succeed({"src", "out"});
  CHECK_EQ(harness::modeOf("out"), 0444u);
  CHECK_EQ(harness::attributes("out"), "user.a=1");
}
