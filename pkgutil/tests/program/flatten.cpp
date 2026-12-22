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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#include <sys/stat.h>
#include <unistd.h>

#include "common/tests/harness/python.h"
#include "files/flatten.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string makeTree(const std::string &name) {
  const std::string dir = ut::tmpDir() + "/" + name;
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir + "/sub/deeper"));
  REQUIRE(ut::makeDirs(dir + "/emptydir"));
  REQUIRE(ut::writeFile(dir + "/a.txt", "hello\n"));
  REQUIRE(ut::writeFile(dir + "/empty", ""));
  REQUIRE(ut::writeFile(dir + "/sub/deeper/b", std::string(3000000, 'x')));
  REQUIRE(ut::makeSymlink("a.txt", dir + "/link"));
  chmod((dir + "/sub").c_str(), 0750);
  return dir;
}

} // unnamed namespace

TEST("a directory is flattened to a package that expands to the same tree") {
  harness::requirePython();
  const std::string dir = makeTree("flat-src");
  const std::string pkg = ut::tmpDir() + "/flat.pkg";
  const harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");

  // An independent reading of the archive.
  harness::runPython(R"(
import struct, zlib, hashlib
import xml.etree.ElementTree as E
d = open('flat.pkg', 'rb').read()
magic, hs, ver, tl, tu, alg = struct.unpack('>4sHHQQI', d[:28])
assert (magic, hs, ver, alg) == (b'xar!', 28, 1, 1)
ctoc = d[hs:hs + tl]
heap = hs + tl
assert d[heap:heap + 20] == hashlib.sha1(ctoc).digest()
toc = E.fromstring(zlib.decompress(ctoc)).find('toc')
names = {}
def walk(e, prefix):
    for f in e.findall('file'):
        path = prefix + f.find('name').text
        names[path] = f
        walk(f, path + '/')
walk(toc, '')
assert sorted(names) == sorted(['a.txt', 'empty', 'emptydir', 'link', 'sub',
                                'sub/deeper', 'sub/deeper/b'])
assert names['link'].find('type').text == 'symlink'
assert names['link'].find('link').text == 'a.txt'
assert names['sub'].find('mode').text == '0750'
assert names['emptydir'].find('type').text == 'directory'
big = names['sub/deeper/b'].find('data')
off = int(big.find('offset').text)
length = int(big.find('length').text)
assert length == 3000000 and d[heap + off:heap + off + length] == b'x' * 3000000
assert hashlib.sha1(b'x' * 3000000).hexdigest() == \
    big.find('archived-checksum').text
assert names['empty'].find('data') is None
)");

  const std::string out = ut::tmpDir() + "/flat-out";
  ut::removeAll(out);
  CHECK_EQ(harness::runTool({"--expand", pkg, out}).status, 0);
  std::string content;
  REQUIRE(ut::readFile(out + "/a.txt", content));
  CHECK_EQ(content, "hello\n");
  REQUIRE(ut::readFile(out + "/sub/deeper/b", content));
  CHECK_EQ(content, std::string(3000000, 'x'));
  CHECK(ut::pathExists(out + "/emptydir"));
  char target[16];
  CHECK_EQ(readlink((out + "/link").c_str(), target, sizeof(target)), 5);
}

TEST("symbolic links are not followed, the output is replaced and refused "
     "inside the tree") {
  const std::string dir = makeTree("flat-links");
  const std::string outside = ut::tmpDir() + "/flat-outside";
  ut::removeAll(outside);
  REQUIRE(ut::makeDirs(outside));
  REQUIRE(ut::writeFile(outside + "/secret", "secret"));
  REQUIRE(ut::makeSymlink(outside, dir + "/escape"));
  const std::string pkg = ut::tmpDir() + "/flat-links.pkg";
  REQUIRE(ut::writeFile(pkg, "old"));
  harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.status, 0);
  std::string bytes;
  REQUIRE(ut::readFile(pkg, bytes));
  CHECK(bytes.compare(0, 4, "xar!") == 0);
  CHECK(bytes.find("secret") == std::string::npos);

  result = harness::runTool({"--flatten", dir, dir + "/inside.pkg"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "Could not open package for creation: " + dir + "/inside.pkg\n");
  CHECK(!ut::pathExists(dir + "/inside.pkg"));

  result = harness::runTool({"--flatten", dir + "/a.txt", pkg});
  CHECK_EQ(result.err, "Could not open directory: " + dir + "/a.txt\n");
  result = harness::runTool({"--flatten", "nonexist", pkg});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "Could not open directory: nonexist\n");
  result =
      harness::runTool({"--flatten", dir, ut::tmpDir() + "/no/such/x.pkg"});
  CHECK_EQ(result.status, 1);
}

TEST("a path inside the tree, also of the root directory") {
  CHECK(files::isInTree("/a/b", "/a/b"));
  CHECK(files::isInTree("/a/b/c.pkg", "/a/b"));
  CHECK(!files::isInTree("/a/bc.pkg", "/a/b"));
  CHECK(!files::isInTree("/a", "/a/b"));
  // Only the function: flattening "/" would walk the whole file system.
  CHECK(files::isInTree("/", "/"));
  CHECK(files::isInTree("/x.pkg", "/"));
  CHECK(files::isInTree("/a/b/x.pkg", "/"));
}

TEST("a tree whose directories have many entries keeps every path") {
  // The list of entries grows during the walk of a directory; the paths of
  // the entries below it must still be right.
  const std::string dir = ut::tmpDir() + "/flat-many";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir + "/d/e"));

  for (int i = 0; i < 40; ++i) {
    REQUIRE(ut::writeFile(dir + "/d/f" + std::to_string(i),
                          std::to_string(i)));
    REQUIRE(ut::writeFile(dir + "/d/e/g" + std::to_string(i), "g"));
  }

  const std::string pkg = ut::tmpDir() + "/flat-many.pkg";
  const harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");

  const std::string out = ut::tmpDir() + "/flat-many-out";
  ut::removeAll(out);
  REQUIRE(harness::runTool({"--expand", pkg, out}).status == 0);

  for (int i = 0; i < 40; ++i) {
    std::string content;
    REQUIRE(ut::readFile(out + "/d/f" + std::to_string(i), content));
    CHECK_EQ(content, std::to_string(i));
    REQUIRE(ut::readFile(out + "/d/e/g" + std::to_string(i), content));
    CHECK_EQ(content, "g");
  }
}
