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

#include <sys/stat.h>
#include <unistd.h>

#include "common/formats/archive/apple-double.h"
#include "common/formats/compress/bzip2.h"
#include "common/formats/compress/gzip.h"
#include "harness/archives.h"
#include "harness/run.h"
#include "test-framework/test.h"

using harness::Sandbox;

namespace {

void makeTree() {
  harness::write("src/a", "a");
  harness::write("src/empty", "");
  harness::write("src/sub/deep/b", "b", 0755);
  harness::makeHardLink("src/a", "src/sub/hard");
  harness::makeLink("../a", "src/sub/l");
}

std::string decompress(const std::string &bytes, bool gzip) {
  compress::MemorySink sink;
  std::string error;

  struct Input : compress::StreamInput {
    explicit Input(const std::string &bytes) : bytes(bytes), at(0) {}

    bool read(uint8_t *buffer, size_t capacity, size_t &count,
              std::string &) override {
      count = bytes.copy(reinterpret_cast<char *>(buffer), capacity, at);
      at += count;
      return true;
    }

    const std::string &bytes;
    size_t at;
  } input(bytes);

  REQUIRE((gzip ? compress::decodeGzipStream(input, sink, error)
                : compress::decodeBzip2Stream(input, sink, error)));
  return std::string(sink.bytes.begin(), sink.bytes.end());
}

} // unnamed namespace

TEST("a ZIP archive of a directory, with and without --keepParent") {
  Sandbox sandbox;
  makeTree();
  harness::succeed({"-c", "-k", "src", "o.zip"});
  CHECK_EQ(harness::zipNames("o.zip"), "a empty sub/ sub/deep/ sub/deep/b "
                                       "sub/hard sub/l");
  CHECK_EQ(harness::zipData("o.zip", "sub/hard"), "a");
  CHECK_EQ(harness::zipData("o.zip", "sub/l"), "../a");

  harness::succeed({"-ck", "--keepParent", "src", "k.zip"});
  CHECK_EQ(harness::zipNames("k.zip").substr(0, 11), "src/ src/a ");

  // "." stores the name of the directory.
  harness::succeed({"-ck", "--keepParent", "src/.", "d.zip"});
  CHECK_EQ(harness::zipNames("d.zip"), harness::zipNames("k.zip"));

  // The same bytes again, also to the standard output.
  harness::succeed({"-ck", "src", "again.zip"});
  CHECK(harness::read("again.zip") == harness::read("o.zip"));
  const harness::Result result = harness::run({"-ck", "src", "-"});
  CHECK_EQ(result.status, 0);
  CHECK(result.out == harness::read("o.zip"));
}

TEST("a ZIP archive of one file") {
  Sandbox sandbox;
  harness::write("dir/f", "f");
  harness::makeLink("f", "dir/link");
  harness::succeed({"-ck", "dir/f", "o.zip"});
  CHECK_EQ(harness::zipNames("o.zip"), "f");
  // A link is stored under the name of its file.
  harness::succeed({"-ck", "--keepParent", "dir/link", "p.zip"});
  CHECK_EQ(harness::zipNames("p.zip"), "dir/f");
  CHECK_EQ(harness::zipData("p.zip", "dir/f"), "f");
  harness::succeed({"-ck", "dir/f/", "q.zip"});
  CHECK_EQ(harness::zipNames("q.zip"), "f");
}

TEST("an archive that is replaced keeps its mode") {
  Sandbox sandbox;
  harness::write("f", "f");
  harness::write("o.zip", "old", 0600);
  harness::succeed({"-ck", "f", "o.zip"});
  CHECK_EQ(harness::modeOf("o.zip"), 0600u);
  CHECK_EQ(harness::zipNames("o.zip"), "f");
}

TEST("a CPIO archive") {
  Sandbox sandbox;
  makeTree();
  harness::succeed({"-c", "src", "o.cpio"});
  const std::string bytes = harness::read("o.cpio");
  CHECK_EQ(harness::cpioNames(bytes),
           ". ./a ./empty ./sub ./sub/deep ./sub/deep/b ./sub/hard ./sub/l");
  const std::vector<harness::CpioFile> files = harness::cpioEntries(bytes);
  REQUIRE(files.size() == 8u);
  // Both names of a file have the data and one inode.
  CHECK_EQ(files[1].entry.ino, files[6].entry.ino);
  CHECK_EQ(files[1].entry.nlink, 2u);
  CHECK_EQ(files[6].data, "a");
  CHECK_EQ(files[7].data, "../a");
  CHECK_EQ(files[7].entry.mode, 0120755u);
  CHECK_EQ(files[5].entry.mode, 0100755u);
  CHECK_EQ(files[7].entry.ino, 6u);

  harness::succeed({"-c", "-z", "src", "o.cpgz"});
  CHECK(decompress(harness::read("o.cpgz"), true) == bytes);
  harness::succeed({"-c", "-j", "src", "o.cpbz2"});
  CHECK(decompress(harness::read("o.cpbz2"), false) == bytes);

  harness::succeed({"-c", "src/sub/deep/b", "f.cpio"});
  CHECK_EQ(harness::cpioNames(harness::read("f.cpio")), ". ./b");
  harness::succeed({"-c", "--keepParent", "src/sub/deep/b", "p.cpio"});
  CHECK_EQ(harness::cpioNames(harness::read("p.cpio")), ". ./deep/b");
  harness::succeed({"-c", "--keepParent", "src/sub", "q.cpio"});
  CHECK_EQ(harness::cpioNames(harness::read("q.cpio")),
           ". ./sub ./sub/deep ./sub/deep/b ./sub/hard ./sub/l");
}

TEST("extended attributes become AppleDouble files") {
  Sandbox sandbox;
  harness::write("src/d/f", "f", 0700);
  harness::write("src/z", "z");

  if (!harness::setAttribute("src/d/f", "user.a", "1"))
    SKIP("no extended attributes here");

  REQUIRE(harness::setAttribute("src/d", "user.b", "2"));
  REQUIRE(harness::setAttribute("src", "user.root", "3"));

  harness::succeed({"-ck", "src", "o.zip"});
  CHECK_EQ(harness::zipNames("o.zip"), "d/ d/f d/._f ._d z");
  const std::string data = harness::zipData("o.zip", "d/._f");
  std::vector<platform::Attribute> attributes;
  REQUIRE(archive::parseAppleDouble(
      std::vector<uint8_t>(data.begin(), data.end()), attributes));
  REQUIRE(attributes.size() == 1u);
  CHECK_EQ(attributes[0].name, "user.a");

  harness::succeed({"-ck", "--sequesterRsrc", "--keepParent", "src", "s.zip"});
  CHECK_EQ(harness::zipNames("s.zip"),
           "src/ src/d/ src/d/f __MACOSX/ __MACOSX/src/ __MACOSX/src/d/ "
           "__MACOSX/src/d/._f __MACOSX/src/._d src/z");

  harness::succeed({"-c", "src", "o.cpio"});
  CHECK_EQ(harness::cpioNames(harness::read("o.cpio")),
           ". ./d ./d/f ./d/._f ./._d ./z");

  harness::succeed({"-ck", "--norsrc", "src", "n.zip"});
  CHECK_EQ(harness::zipNames("n.zip"), "d/ d/f z");
  harness::succeed({"-ck", "--noextattr", "--noqtn", "src", "e.zip"});
  CHECK(harness::read("e.zip") == harness::read("o.zip"));
}

TEST("the quarantine attribute has its AppleDouble form in archives") {
  Sandbox sandbox;
  harness::write("src/f", "f");

  if (!harness::setAttribute("src/f", "com.apple.quarantine", "0081;1;t;"))
    SKIP("no extended attributes here");

  harness::succeed({"-ck", "src", "o.zip"});
  const std::string data = harness::zipData("o.zip", "._f");
  std::vector<platform::Attribute> attributes;
  REQUIRE(archive::parseAppleDouble(
      std::vector<uint8_t>(data.begin(), data.end()), attributes));
  REQUIRE(attributes.size() == 1u);
  CHECK_EQ(std::string(attributes[0].data.begin(), attributes[0].data.end()),
           std::string("q/0081;1;t;\0", 12));

  harness::succeed({"-xk", "o.zip", "out"});
  CHECK_EQ(harness::attributes("out/f"), "com.apple.quarantine=0081;1;t;");
}

TEST("a real ._ file is kept instead of the attributes") {
  Sandbox sandbox;
  harness::write("src/f", "f");
  harness::write("src/._f", "mine");

  if (!harness::setAttribute("src/f", "user.a", "1"))
    SKIP("no extended attributes here");

  const harness::Result result = harness::run({"-ck", "src", "o.zip"});
  CHECK_EQ(result.status, 0);
  CHECK(result.err.find("are left out") != std::string::npos);
  CHECK_EQ(harness::zipNames("o.zip"), "._f f");
  CHECK_EQ(harness::zipData("o.zip", "._f"), "mine");
}

TEST("the archive and its temporary file are left out of the source") {
  Sandbox sandbox;
  harness::write("src/a", "a");
  harness::write("src/o.zip", "old");
  harness::succeed({"-ck", "src", "src/o.zip"});
  CHECK_EQ(harness::zipNames("src/o.zip"), "a");
  CHECK_EQ(harness::tree("src"), "a o.zip");
}

TEST("no archive appears after an error") {
  Sandbox sandbox;
  harness::write("src/a", "a");
  harness::write("old", "old");
  harness::fail({"-ck", "nope", "o.zip"},
                "ditto: Cannot get the real path for source 'nope'\n");
  harness::makeDirectory("empty");
  harness::fail({"-ck", "empty", "old"},
                "ditto: No files for PKZip archive\n");
  CHECK_EQ(harness::read("old"), "old");
  harness::fail({"-c", "src/a", "src/a"},
                "ditto: src/a: 'src/a' is the input\n");
  CHECK_EQ(harness::read("src/a"), "a");
  harness::makeDirectory("dir");
  harness::fail({"-c", "src", "dir"}, "ditto: dir: Is a directory\n");

  if (geteuid() != 0) {
    harness::write("src/noread", "x", 0);
    harness::fail({"-ck", "src", "old"},
                  "ditto: ./src/./noread: Permission denied\n");
    CHECK_EQ(harness::read("old"), "old");
    CHECK_EQ(harness::tree("."), "dir/ empty/ old src/ src/a src/noread");
  }
}

TEST("a \"._\" file is in the way of attributes only if it is archived") {
  Sandbox sandbox;
  harness::write("src/f", "f");
  harness::write("src/._f", "own");

  if (!harness::setAttribute("src/f", "com.example.a", "v"))
    SKIP("no extended attributes here");

  const std::string warning =
      "ditto: ./src: the extended attributes are left out, as ._f is a file "
      "of its own\n";
  const std::string warned = "ditto: ./src/./f: the extended attributes are "
                             "left out, as ._f is a file of its own\n";
  harness::Result result = harness::run({"-ck", "src", "all.zip"});
  CHECK_EQ(result.err, warned);
  CHECK_EQ(harness::zipData("all.zip", "._f"), "own");

  // A single file.
  harness::succeed({"-ck", "src/f", "one.zip"});
  CHECK_EQ(harness::zipNames("one.zip"), "f ._f");
  CHECK(harness::zipData("one.zip", "._f") != "own");

  // The archive itself is not part of it.
  harness::write("self/f", "f");
  harness::write("self/._f", "old");
  REQUIRE(harness::setAttribute("self/f", "com.example.a", "v"));
  harness::succeed({"-ck", "self", "self/._f"});
  CHECK_EQ(harness::zipNames("self/._f"), "f ._f");

  // Below __MACOSX, "._f" beside "f" is another name.
  harness::succeed({"-ck", "--sequesterRsrc", "src", "seq.zip"});
  CHECK_EQ(harness::zipNames("seq.zip"), "._f f __MACOSX/ __MACOSX/._f");

  harness::write("src/__MACOSX/._f", "real");
  result = harness::run({"-ck", "--sequesterRsrc", "src", "real.zip"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "ditto: ./src/./f: the extended attributes are left "
                       "out, as __MACOSX/._f is a file of its own\n");
  CHECK_EQ(harness::zipData("real.zip", "__MACOSX/._f"), "real");

  // A directory __MACOSX that comes after the attributes made one.
  harness::write("two/A", "a");
  harness::write("two/__MACOSX/x", "x");
  REQUIRE(harness::setAttribute("two/A", "com.example.a", "v"));
  harness::succeed({"-ck", "--sequesterRsrc", "two", "two.zip"});
  CHECK_EQ(harness::zipNames("two.zip"),
           "A __MACOSX/ __MACOSX/._A __MACOSX/x");
}

TEST("times before 1970 and after 2038") {
  Sandbox sandbox;
  harness::write("src/old", "o");
  harness::write("src/new", "n");
  harness::setTime("src/old", -315619200, 0); // 1960
  harness::setTime("src/new", 2214000000L, 0); // 2040

  if (harness::timeOf("src/new") != "2214000000.0")
    SKIP("no times after 2038 here");

  harness::succeed({"-ck", "src", "o.zip"});
  harness::succeed({"-xk", "o.zip", "out"});
  CHECK_EQ(harness::timeOf("out/old"), "-315619200.0");
  CHECK_EQ(harness::timeOf("out/new"), "2214000000.0");

  // The header has no sign: the low 32 bits, as Apple's tool writes them.
  harness::succeed({"-c", "src", "o.cpio"});

  for (const harness::CpioFile &file :
       harness::cpioEntries(harness::read("o.cpio"))) {
    if (file.entry.name == "./old")
      CHECK_EQ(file.entry.mtime, 3979348096u);
    else if (file.entry.name == "./new")
      CHECK_EQ(file.entry.mtime, 2214000000u);
  }
}
