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

#include <sys/resource.h>
#include <sys/stat.h>
#include <cstdlib>
#include <unistd.h>

#include "common/base/platform/directory.h"
#include "common/base/util/text.h"
#include "common/formats/archive/xar.h"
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

// --flatten has a directory open for each level; the limit of macOS is 256
// open files.
void allowDeepTrees() {
  struct rlimit limit;
  REQUIRE(getrlimit(RLIMIT_NOFILE, &limit) == 0);

  if (limit.rlim_cur < 1024) {
    limit.rlim_cur = 1024;
    REQUIRE(setrlimit(RLIMIT_NOFILE, &limit) == 0);
  }
}

// A component directory as --expand writes it: PackageInfo and a Scripts
// directory with what a package can have there.
void makeComponent(const std::string &dir) {
  const std::string scripts = dir + "/Scripts";
  REQUIRE(ut::makeDirs(scripts + "/sub"));
  REQUIRE(ut::makeDirs(scripts + "/emptydir"));
  REQUIRE(ut::makeDirs(scripts + "/Payload"));
  REQUIRE(ut::writeFile(dir + "/PackageInfo", "<pkg-info/>\n"));
  REQUIRE(ut::writeFile(scripts + "/postinstall", "#!/bin/sh\nexit 0\n"));
  REQUIRE(ut::writeFile(scripts + "/sub/data", std::string(100000, 'd')));
  REQUIRE(ut::writeFile(scripts + "/h1", "linked"));
  REQUIRE(::link((scripts + "/h1").c_str(), (scripts + "/h2").c_str()) == 0);
  REQUIRE(ut::makeSymlink("sub/data", scripts + "/link"));
  chmod((scripts + "/postinstall").c_str(), 0755);
  chmod((scripts + "/sub/data").c_str(), 0640);
}

// Reads the Scripts members of 'package' with Python, checks that each is a
// file with one gzip member of a cpio archive, and lists what is in them.
void checkScriptsMembers(const std::string &package,
                         const std::string &members) {
  harness::runPython(R"(
import struct, sys, zlib
import xml.etree.ElementTree as E
d = open(sys.argv[1], 'rb').read()
hs, tl = struct.unpack('>H', d[4:6])[0], struct.unpack('>Q', d[8:16])[0]
toc = E.fromstring(zlib.decompress(d[hs:hs + tl])).find('toc')
found = []
def cpio(c):
    out, o = [], 0
    while True:
        assert c[o:o + 6] == b'070707'
        v, at = [], o + 6
        for w in (6, 6, 6, 6, 6, 6, 6, 11, 6, 11):
            v.append(int(c[at:at + w], 8))
            at += w
        name = c[o + 76:o + 76 + v[8] - 1].decode()
        data = c[o + 76 + v[8]:o + 76 + v[8] + v[9]]
        o += 76 + v[8] + v[9]
        if name == 'TRAILER!!!':
            assert len(c) % 512 == 0 and not any(c[o:])
            return out
        out.append((name, v[1], '%o' % v[2], v[3], v[4], v[5], data))
def walk(e, prefix):
    for f in e.findall('file'):
        path = prefix + f.find('name').text
        if path.split('/')[-1] == 'Scripts':
            assert f.find('type').text == 'file'
            assert f.find('mode').text == '0644'
            assert not f.findall('file')
            data = f.find('data')
            at = hs + tl + int(data.find('offset').text)
            z = zlib.decompressobj(31)
            raw = z.decompress(d[at:at + int(data.find('length').text)])
            assert z.eof and not z.unused_data
            entries = cpio(raw)
            assert [x[0] for x in entries] == [
                '.', './Payload', './emptydir', './h1', './h2', './link',
                './postinstall', './sub', './sub/data'], entries
            byName = {x[0]: x for x in entries}
            assert byName['./postinstall'][2] == '100755'
            assert byName['./postinstall'][6] == b'#!/bin/sh\nexit 0\n'
            assert byName['./sub/data'][2] == '100640'
            assert byName['./sub/data'][6] == b'd' * 100000
            assert byName['./link'][2] == '120755'
            assert byName['./link'][6] == b'sub/data'
            assert byName['./h1'][1] == byName['./h2'][1]
            assert byName['./h1'][5] == byName['./h2'][5] == 2
            assert byName['./h2'][6] == b'linked'
            assert byName['.'][5] == 9
            assert all(x[3] == 0 and x[4] == 0 for x in entries)
            found.append(path)
        walk(f, path + '/')
walk(toc, '')
assert ','.join(sorted(found)) == sys.argv[2], found
)",
                     {package, members});
}

// --expand of 'package' gives the Scripts of makeComponent() again.
void checkExpandedScripts(const std::string &dir) {
  std::string text;
  REQUIRE(ut::readFile(dir + "/postinstall", text));
  CHECK_EQ(text, "#!/bin/sh\nexit 0\n");
  REQUIRE(ut::readFile(dir + "/sub/data", text));
  CHECK_EQ(text, std::string(100000, 'd'));
  struct stat info, first, second;
  REQUIRE(stat((dir + "/postinstall").c_str(), &info) == 0);
  CHECK_EQ(info.st_mode & 0777u, 0755u);
  REQUIRE(lstat((dir + "/h1").c_str(), &first) == 0);
  REQUIRE(lstat((dir + "/h2").c_str(), &second) == 0);
  CHECK_EQ(first.st_ino, second.st_ino);
  char target[16];
  CHECK_EQ(readlink((dir + "/link").c_str(), target, sizeof(target)), 8);
  CHECK(ut::pathExists(dir + "/emptydir"));
}

} // unnamed namespace

TEST("the Scripts directory of a component package is packed again") {
  harness::requirePython();
  const std::string dir = ut::tmpDir() + "/component";
  makeComponent(dir);
  const std::string pkg = ut::tmpDir() + "/component.pkg";
  harness::Result result = harness::runTool({"--flatten", dir, pkg});
  REQUIRE(result.status == 0);
  CHECK_EQ(result.err, "");
  checkScriptsMembers(pkg, "Scripts");

  // The same tree gives the same bytes.
  const std::string again = ut::tmpDir() + "/component-again.pkg";
  setenv("SOURCE_DATE_EPOCH", "1700000000", 1);
  REQUIRE(harness::runTool({"--flatten", dir, pkg}).status == 0);
  REQUIRE(harness::runTool({"--flatten", dir, again}).status == 0);
  unsetenv("SOURCE_DATE_EPOCH");
  std::string first, second;
  REQUIRE(ut::readFile(pkg, first));
  REQUIRE(ut::readFile(again, second));
  CHECK(first == second);

  const std::string out = ut::tmpDir() + "/component-out";
  result = harness::runTool({"--expand", pkg, out});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  checkExpandedScripts(out + "/Scripts");
}

TEST("the Scripts directories of a product archive are packed again") {
  harness::requirePython();
  const std::string dir = ut::tmpDir() + "/product";
  REQUIRE(ut::makeDirs(dir));
  REQUIRE(ut::writeFile(dir + "/Distribution", "<installer-gui-script/>\n"));
  makeComponent(dir + "/a.pkg");
  makeComponent(dir + "/b.pkg");
  const std::string pkg = ut::tmpDir() + "/product.pkg";
  harness::Result result = harness::runTool({"--flatten", dir, pkg});
  REQUIRE(result.status == 0);
  checkScriptsMembers(pkg, "a.pkg/Scripts,b.pkg/Scripts");

  const std::string out = ut::tmpDir() + "/product-out";
  result = harness::runTool({"--expand-full", pkg, out});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  checkExpandedScripts(out + "/a.pkg/Scripts");
  checkExpandedScripts(out + "/b.pkg/Scripts");
}

TEST("a Scripts directory with more than 1 GiB of files is refused") {
  const std::string dir = ut::tmpDir() + "/scripts-big";
  const std::string pkg = ut::tmpDir() + "/scripts-big.pkg";
  REQUIRE(ut::makeDirs(dir + "/Scripts"));
  REQUIRE(ut::writeFile(dir + "/Scripts/big", ""));
  // A sparse file: nothing of it is read.
  REQUIRE(truncate((dir + "/Scripts/big").c_str(), (1 << 30) + 1) == 0);
  const harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "pkgutil: 'Scripts' has more than 1073741824 bytes of "
                       "files\n");
  CHECK(!ut::pathExists(pkg));
}

TEST("a Scripts file stays, a Scripts symbolic link is refused") {
  const std::string dir = ut::tmpDir() + "/scripts-kinds";
  const std::string pkg = ut::tmpDir() + "/scripts-kinds.pkg";
  REQUIRE(ut::makeDirs(dir + "/target"));
  REQUIRE(ut::writeFile(dir + "/Scripts", "packed bytes"));
  REQUIRE(harness::runTool({"--flatten", dir, pkg}).status == 0);
  std::string bytes;
  REQUIRE(ut::readFile(pkg, bytes));
  CHECK_CONTAINS(bytes, "packed bytes");

  REQUIRE(unlink((dir + "/Scripts").c_str()) == 0);
  REQUIRE(ut::makeSymlink("target", dir + "/Scripts"));
  ut::removeAll(pkg);
  const harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "pkgutil: 'Scripts' is a symbolic link; --flatten does "
                       "not follow it\n");
  CHECK(!ut::pathExists(pkg));
}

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
  // A link to the directory is not followed.
  const std::string alias = ut::tmpDir() + "/flat-alias";
  ut::removeAll(alias);
  REQUIRE(ut::makeSymlink(dir, alias));
  result = harness::runTool({"--flatten", alias, pkg});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "Could not open directory: " + alias + "\n");
  result = harness::runTool({"--flatten", "nonexist", pkg});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "Could not open directory: nonexist\n");
  result =
      harness::runTool({"--flatten", dir, ut::tmpDir() + "/no/such/x.pkg"});
  CHECK_EQ(result.status, 1);
}

TEST("a Payload directory, as --expand-full writes it, is refused") {
  const std::string pkg = ut::tmpDir() + "/payload.pkg";
  const char *const paths[] = {"Payload", "component.pkg/Payload"};

  for (const char *path : paths) {
    const std::string dir = ut::tmpDir() + "/payload-dir";
    ut::removeAll(dir);
    ut::removeAll(pkg);
    REQUIRE(ut::makeDirs(dir + "/" + path + "/usr"));
    REQUIRE(ut::writeFile(dir + "/" + path + "/usr/file", "data"));
    const harness::Result result = harness::runTool({"--flatten", dir, pkg});
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.err,
             "pkgutil: '" + std::string(path) +
                 "' is a directory, as --expand-full writes it; use --expand "
                 "to get a payload that --flatten can pack\n");
    CHECK(!ut::pathExists(pkg));
  }

  // Deeper down, and as a file, the name means nothing.
  const std::string dir = ut::tmpDir() + "/payload-other";
  REQUIRE(ut::makeDirs(dir + "/component.pkg/files/Payload"));
  REQUIRE(ut::writeFile(dir + "/Payload", "cpio"));
  const harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
}

TEST("SOURCE_DATE_EPOCH is the creation time of a flattened package") {
  harness::requirePython();
  const std::string dir = makeTree("epoch-src");
  const std::string pkg = ut::tmpDir() + "/epoch.pkg";

  setenv("SOURCE_DATE_EPOCH", "never", 1);
  harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err,
           "pkgutil: SOURCE_DATE_EPOCH is not a number of seconds: "
           "\"never\"\n");
  CHECK(!ut::pathExists(pkg));

  // The last second that fits: nanoseconds would not fit in 64 bits.
  setenv("SOURCE_DATE_EPOCH", "253402300799", 1);
  result = harness::runTool({"--flatten", dir, pkg});
  unsetenv("SOURCE_DATE_EPOCH");
  CHECK_EQ(result.status, 0);
  harness::runPython(R"(
import struct, zlib
d = open('epoch.pkg', 'rb').read()
hs, tl = struct.unpack('>H', d[4:6])[0], struct.unpack('>Q', d[8:16])[0]
toc = zlib.decompress(d[hs:hs + tl])
assert b'<creation-time>9999-12-31T23:59:59Z</creation-time>' in toc, toc
)");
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

TEST("names and link targets that XML cannot hold are refused") {
  struct Case {
    const char *name;   // of the entry in the directory "sub"
    const char *target; // of a symbolic link; null for a file
    const char *error;
  };
  const Case cases[] = {
#ifndef __APPLE__
      // The file systems of macOS refuse such names.
      {"a\xff", nullptr, "the name of 'sub/a\\xff'"},
      {"\xc0\xaf", nullptr, "the name of 'sub/\\xc0\\xaf'"},
      {"\xef\xbf\xbe", nullptr, "the name of 'sub/\\xef\\xbf\\xbe'"},
#endif
      {"a\x01", nullptr, "the name of 'sub/a\\x01'"},
      {"\xc3\xa9\x1b", nullptr, "the name of 'sub/\\xc3\\xa9\\x1b'"},
      {"l", "x\xc0", "the target of the symbolic link 'sub/l'"},
      {"l", "x\x02", "the target of the symbolic link 'sub/l'"}};

  for (const Case &entry : cases) {
    ut::Context context(entry.error);
    const std::string dir = ut::tmpDir() + "/flat-bad";
    const std::string pkg = ut::tmpDir() + "/flat-bad.pkg";
    ut::removeAll(dir);
    REQUIRE(ut::makeDirs(dir + "/sub"));
    const std::string path = dir + "/sub/" + entry.name;

    if (entry.target != nullptr)
      REQUIRE(ut::makeSymlink(entry.target, path));
    else
      REQUIRE(ut::writeFile(path, "x"));

    ut::removeAll(pkg);
    const harness::Result result = harness::runTool({"--flatten", dir, pkg});
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.err, "pkgutil: " + std::string(entry.error) +
                             " is not UTF-8 text that XML can hold\n");
    CHECK(!ut::pathExists(pkg));
  }
}

TEST("names with tabs, line ends and other UTF-8 are kept") {
  const std::string dir = ut::tmpDir() + "/flat-text";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir));
  const std::string name = "a\tb\nc\rd <&> \xc3\xa9\xf0\x9f\x98\x80\x7f";
  REQUIRE(ut::writeFile(dir + "/" + name, "content"));
  const std::string pkg = ut::tmpDir() + "/flat-text.pkg";
  REQUIRE(harness::runTool({"--flatten", dir, pkg}).status == 0);
  const std::string out = ut::tmpDir() + "/flat-text-out";
  ut::removeAll(out);
  REQUIRE(harness::runTool({"--expand", pkg, out}).status == 0);
  std::string content;
  REQUIRE(ut::readFile(out + "/" + name, content));
  CHECK_EQ(content, "content");
}

TEST("the deepest tree that the reader takes is flattened, a deeper one is "
     "refused") {
  allowDeepTrees();
  const std::string dir = ut::tmpDir() + "/flat-deep";
  const std::string pkg = ut::tmpDir() + "/flat-deep.pkg";
  ut::removeAll(dir);
  // Directories at the levels 1 to MaxXarDepth - 1, then a file and an
  // empty directory at the deepest level.
  std::string below;

  for (unsigned i = 1; i < archive::MaxXarDepth; ++i)
    below += "d/";

  REQUIRE(ut::makeDirs(dir + "/" + below + "e"));
  REQUIRE(ut::writeFile(dir + "/" + below + "f", "deep"));
  harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.err, "");
  REQUIRE(result.status == 0);
  const std::string out = ut::tmpDir() + "/flat-deep-out";
  ut::removeAll(out);
  result = harness::runTool({"--expand", pkg, out});
  CHECK_EQ(result.err, "");
  REQUIRE(result.status == 0);
  std::string content;
  REQUIRE(ut::readFile(out + "/" + below + "f", content));
  CHECK_EQ(content, "deep");
  CHECK(ut::pathExists(out + "/" + below + "e"));

  for (const bool directory : {false, true}) {
    ut::Context context(directory ? "a directory" : "a file");
    const std::string path = below + "e/x";

    if (directory)
      REQUIRE(ut::makeDirs(dir + "/" + path));
    else
      REQUIRE(ut::writeFile(dir + "/" + path, "x"));

    ut::removeAll(pkg);
    result = harness::runTool({"--flatten", dir, pkg});
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.err, "pkgutil: '" + path + "' is nested more than " +
                             std::to_string(archive::MaxXarDepth) +
                             " levels deep\n");
    CHECK(!ut::pathExists(pkg));
    ut::removeAll(dir + "/" + path);
  }
}

TEST("the memory of --flatten does not grow with the depth of the files") {
  allowDeepTrees();
  // One copy of the elements at each level would need more than 1 GB.
  const std::string dir = ut::tmpDir() + "/flat-memory";
  const std::string pkg = ut::tmpDir() + "/flat-memory.pkg";
  ut::removeAll(dir);
  std::string below = dir;

  for (unsigned i = 1; i < archive::MaxXarDepth; ++i)
    below += "/d";

  REQUIRE(ut::makeDirs(below));

  for (int i = 0; i < 4000; ++i)
    REQUIRE(ut::writeFile(below + "/" + std::to_string(i), ""));

  const auto peak = [] {
    struct rusage usage;
    REQUIRE(getrusage(RUSAGE_SELF, &usage) == 0);
#ifdef __APPLE__
    return static_cast<uint64_t>(usage.ru_maxrss) >> 20;
#else
    return static_cast<uint64_t>(usage.ru_maxrss) >> 10;
#endif
  };
  const uint64_t before = peak();
  const harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.status, 0);
  ut::Context context(std::to_string(peak() - before) + " MiB more");
  CHECK(peak() - before < 500);
  ut::removeAll(dir);
}

TEST("a tree whose table of contents would be too large to read is refused") {
  // Links with long targets of '&', which the table writes as "&amp;": few
  // entries give more than archive::MaxXarTocSize.
  const std::string dir = ut::tmpDir() + "/flat-large";
  const std::string pkg = ut::tmpDir() + "/flat-large.pkg";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir));
  const std::string target(1000, '&');
  const size_t count = archive::MaxXarTocSize / (5 * target.size()) + 1;

  for (size_t i = 0; i < count; ++i)
    REQUIRE(ut::makeSymlink(target, dir + "/l" + std::to_string(i)));

  const harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.status, 1);
  CHECK(util::startsWith(result.err, "pkgutil: the table of contents of the "
                                     "package would have "));
  CHECK_CONTAINS(result.err,
                 " bytes, more than the 67108864 that can be read\n");
  CHECK(!ut::pathExists(pkg));
  ut::removeAll(dir);
}

TEST("a tree with more data than --expand writes is refused") {
  const std::string dir = ut::tmpDir() + "/flat-data";
  const std::string pkg = ut::tmpDir() + "/flat-data.pkg";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir));
  REQUIRE(ut::writeFile(dir + "/a", ""));

  // A sparse file; nothing of it is read.
  if (truncate((dir + "/a").c_str(), off_t(32) << 30) != 0)
    SKIP("the file system has no file of 32 GiB");

  REQUIRE(link((dir + "/a").c_str(), (dir + "/b").c_str()) == 0);
  REQUIRE(ut::writeFile(dir + "/c", "x"));
  const harness::Result result = harness::runTool({"--flatten", dir, pkg});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "pkgutil: the files have more than the 68719476736 "
                       "bytes that --expand writes\n");
  CHECK(!ut::pathExists(pkg));
  ut::removeAll(dir);
}

TEST("a tree with more bytes of paths than the reader takes is refused") {
  allowDeepTrees();
  const std::string dir = ut::tmpDir() + "/flat-paths";
  const std::string pkg = ut::tmpDir() + "/flat-paths.pkg";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir));
  // Each directory is made in the one before, as the whole path is longer than
  // the system takes.
  const std::string name(250, 'd');
  const unsigned levels = archive::MaxXarDepth - 1;
  platform::Directory at, next;
  REQUIRE(at.openRoot(dir));

  for (unsigned i = 0; i < levels; ++i) {
    REQUIRE(at.makeChild(name, next));
    at.swap(next);
  }

  const size_t length = levels * (name.size() + 1);

  for (size_t i = 0; i <= archive::MaxXarPathBytes / length; ++i) {
    platform::FileWriter writer;
    REQUIRE(at.createFile(std::to_string(i), writer) && writer.close());
  }

  const harness::Result result = harness::runTool({"--flatten", dir, pkg});

  // Take the upper directories away, so that the paths are short enough to
  // remove the rest.
  const std::string first = dir + "/" + name, up = dir + "/up";

  for (unsigned i = 1; i < levels; ++i) {
    REQUIRE(rename((first + "/" + name).c_str(), up.c_str()) == 0);
    REQUIRE(rmdir(first.c_str()) == 0);
    REQUIRE(rename(up.c_str(), first.c_str()) == 0);
  }

  CHECK_EQ(result.status, 1);
  CHECK(util::startsWith(result.err, "pkgutil: the paths have "));
  CHECK_CONTAINS(result.err, " bytes, more than the 268435456 that can be "
                             "read\n");
  CHECK(!ut::pathExists(pkg));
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

// Apple's pkgutil on macOS 27 cannot expand a package with hard link
// entries, also not one that it wrote.
TEST("hard links are stored as copies") {
  const std::string dir = ut::tmpDir() + "/linked";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir + "/sub"));
  REQUIRE(ut::writeFile(dir + "/a", "hard\n"));
  REQUIRE(::link((dir + "/a").c_str(), (dir + "/b").c_str()) == 0);
  REQUIRE(::link((dir + "/a").c_str(), (dir + "/sub/c").c_str()) == 0);
  const std::string package = ut::tmpDir() + "/linked.pkg";
  CHECK_EQ(harness::runTool({"--flatten", dir, package}).status, 0);

  const std::string out = ut::tmpDir() + "/linked.out";
  ut::removeAll(out);
  CHECK_EQ(harness::runTool({"--expand", package, out}).status, 0);
  struct stat info;

  for (const char *name : {"/a", "/b", "/sub/c"}) {
    std::string content;
    CHECK(ut::readFile(out + name, content));
    CHECK_EQ(content, "hard\n");
    CHECK(stat((out + name).c_str(), &info) == 0);
    CHECK_EQ(info.st_nlink, 1u);
  }
}

TEST("a FIFO or socket is refused with its name") {
  const std::string dir = ut::tmpDir() + "/special";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir + "/Scripts"));
  REQUIRE(mkfifo((dir + "/Scripts/pipe").c_str(), 0600) == 0);
  const std::string package = ut::tmpDir() + "/special.pkg";
  harness::Result result = harness::runTool({"--flatten", dir, package});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err, "pkgutil: 'Scripts/pipe' is a FIFO, socket or device, "
                       "which --flatten does not store\n");
  CHECK(!ut::pathExists(package));
}

// The layout of a package, byte for byte: the table of contents, the order of
// the heap and the Scripts archive. Python builds the expected bytes from the
// file system and the format; only the compressed bytes are taken from the
// package, since they depend on the library.
TEST("the bytes that --flatten writes are fixed") {
  const std::string dir = ut::tmpDir() + "/layout";
  const std::string package = ut::tmpDir() + "/layout.pkg";
  ut::removeAll(dir);
  harness::runPython(R"(
import os, sys
d = sys.argv[1]
def put(name, data, mode=0o644):
    with open(os.path.join(d, name), 'wb') as f:
        f.write(data)
    os.chmod(os.path.join(d, name), mode)
os.makedirs(os.path.join(d, 'comp/Scripts/sub'))
os.mkdir(os.path.join(d, 'dir'))
put('comp/PackageInfo', b'<pkg-info/>\n')
put('comp/Scripts/postinstall', b'#!/bin/sh\nexit 0\n', 0o755)
put('comp/Scripts/sub/h1', b'linked' * 100, 0o640)
os.link(os.path.join(d, 'comp/Scripts/sub/h1'),
        os.path.join(d, 'comp/Scripts/sub/h2'))
os.symlink('sub/h1', os.path.join(d, 'comp/Scripts/link'))
put('dir/a', b'hello\n')
put('empty', b'')
os.symlink('dir/a', os.path.join(d, 'link'))
# 'special' is a file with no permissions for the group and others.
put('special', b'x' * 3000000, 0o4600)
try:
    os.setxattr(os.path.join(d, 'dir/a'), 'user.com.example.k', b'value')
    os.setxattr(os.path.join(d, 'special'), 'user.b', b'2')
    os.setxattr(os.path.join(d, 'special'), 'user.a', b'')
except (AttributeError, OSError):  # Python has them on Linux only
    pass
for base, dirs, files in os.walk(d, topdown=False):
    for n in files + dirs:
        os.utime(os.path.join(base, n), (1500000000, 1500000000),
                 follow_symlinks=False)
os.chmod(os.path.join(d, 'dir'), 0o750)
os.chmod(os.path.join(d, 'comp'), 0o755)
os.chmod(os.path.join(d, 'comp/Scripts/sub'), 0o755)
os.chmod(os.path.join(d, 'comp/Scripts'), 0o700)
)",
                     {dir});
  {
    ut::ScopedEnv epoch("SOURCE_DATE_EPOCH", "1700000000");
    REQUIRE(harness::runTool({"--flatten", dir, package}).status == 0);
  }
  harness::runPython(R"(
import hashlib, os, stat, struct, sys, time, zlib
d, package = sys.argv[1], sys.argv[2]
raw = open(package, 'rb').read()
magic, size, version, packed, unpacked, alg = struct.unpack('>4sHHQQI',
                                                            raw[:28])
assert (magic, size, version, alg) == (b'xar!', 28, 1, 1)
toc = zlib.decompress(raw[28:28 + packed])
assert len(toc) == unpacked
heap = raw[28 + packed:]
assert heap[:20] == hashlib.sha1(raw[28:28 + packed]).digest()

def octal(v, w):
    return b'%0*o' % (w, v)

def cpio(root):
    out, links, inodes = [], {}, {}
    entries = []
    def walk(path, name):
        entries.append((path, name))
        if stat.S_ISDIR(os.lstat(path).st_mode):
            for n in sorted(os.listdir(path), key=os.fsencode):
                walk(os.path.join(path, n), name + '/' + n)
    walk(root, '.')
    for path, name in entries:
        s = os.lstat(path)
        if stat.S_ISREG(s.st_mode):
            links[s.st_ino] = links.get(s.st_ino, 0) + 1
    ino = 0
    for path, name in entries:
        s = os.lstat(path)
        data, nlink, number = b'', 1, ino
        if stat.S_ISDIR(s.st_mode):
            mode = 0o40000 | stat.S_IMODE(s.st_mode)
            nlink = len(os.listdir(path)) + 2
        elif stat.S_ISLNK(s.st_mode):
            mode, data = 0o120755, os.fsencode(os.readlink(path))
        else:
            mode = 0o100000 | stat.S_IMODE(s.st_mode)
            data = open(path, 'rb').read()
            nlink = links[s.st_ino]
            if nlink > 1:
                number = inodes.setdefault(s.st_ino, ino)
        if number == ino:
            ino += 1
        e = name.encode() + b'\0'
        out.append(b'070707' + b''.join(
            octal(v, w) for v, w in ((0, 6), (number, 6), (mode, 6), (0, 6),
                                     (0, 6), (nlink, 6), (0, 6),
                                     (int(s.st_mtime), 11), (len(e), 6),
                                     (len(data), 11))) + e + data)
    e = b'TRAILER!!!\0'
    out.append(b'070707' + b''.join(
        octal(v, w) for v, w in ((0, 6), (ino, 6), (0, 6), (0, 6), (0, 6),
                                 (1, 6), (0, 6), (0, 11), (len(e), 6),
                                 (0, 11))) + e)
    out = b''.join(out)
    return out + b'\0' * (-len(out) % 512)

# The items in the order of their ids.
items = []
def collect(path, level, inside):
    for n in sorted(os.listdir(path), key=os.fsencode):
        p = os.path.join(path, n)
        item = {'path': p, 'name': n, 'id': len(items) + 1, 'kids': [],
                'packed': not inside and n == 'Scripts', 'inside': inside}
        items.append(item)
        if stat.S_ISDIR(os.lstat(p).st_mode):
            start = len(items)
            collect(p, level + 1, inside or item['packed'])
            item['kids'] = [i for i in items[start:]
                            if os.path.dirname(i['path']) == p]
    return items
collect(d, 1, False)

blobs, offset = [], 20
def place(data):
    global offset
    at = offset
    blobs.append(data)
    offset += len(data)
    return at

def stored(tag, data, at, sha, indent, before=''):
    p = ' ' * indent
    return ('%s<%s>\n' % (p, tag) + before +
            '%s <length>%d</length>\n' % (p, len(data)) +
            '%s <offset>%d</offset>\n' % (p, at) +
            '%s <size>%d</size>\n' % (p, len(data)) +
            '%s <encoding style="application/octet-stream"/>\n' % p +
            '%s <extracted-checksum style="sha1">%s</extracted-checksum>\n'
            % (p, sha) +
            '%s <archived-checksum style="sha1">%s</archived-checksum>\n'
            % (p, sha) +
            '%s</%s>\n' % (p, tag.split()[0]))

for item in items:
    if item['inside']:
        continue
    p = item['path']
    s = os.lstat(p)
    item['stat'] = s
    item['ea'] = []
    if not item['packed'] and not stat.S_ISDIR(s.st_mode):
        try:
            names = os.listxattr(p, follow_symlinks=False)
        except (AttributeError, OSError):
            names = []
        for name in sorted(n for n in names if n.startswith('user.')):
            data = os.getxattr(p, name, follow_symlinks=False)
            item['ea'].append((name[5:], data, place(data)))
    if item['packed']:
        at = 28 + packed
        want = cpio(p)
        # The gzip bytes are those of the package.
        z = zlib.decompressobj(31)
        member = raw[at + offset:]
        assert z.decompress(member) == want
        data = member[:len(member) - len(z.unused_data)]
        item['data'] = (data, place(data))
    elif stat.S_ISREG(s.st_mode):
        data = open(p, 'rb').read()
        if data:
            item['data'] = (data, place(data))

def stamp(t):
    return time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime(t))

def emit(item, indent):
    s, p = item['stat'], ' ' * indent
    out = '%s<file id="%d">\n' % (p, item['id'])
    for k, (name, data, at) in enumerate(item['ea']):
        sha = hashlib.sha1(data).hexdigest()
        out += stored('ea id="%d"' % k, data, at, sha, indent + 1,
                      '%s  <name>%s</name>\n' % (p, name))
    if 'data' in item:
        data, at = item['data']
        out += stored('data', data, at, hashlib.sha1(data).hexdigest(),
                      indent + 1)
    out += '%s <mtime>%s</mtime>\n' % (p, stamp(s.st_mtime))
    mode = 0o644 if item['packed'] else stat.S_IMODE(s.st_mode)
    out += '%s <mode>%04o</mode>\n' % (p, mode)
    out += '%s <deviceno>%d</deviceno>\n' % (p, s.st_dev)
    out += '%s <inode>%d</inode>\n' % (p, s.st_ino)
    if item['packed']:
        kind = 'file'
    elif stat.S_ISLNK(s.st_mode):
        out += '%s <link>%s</link>\n' % (p, os.readlink(item['path']))
        kind = 'symlink'
    elif stat.S_ISDIR(s.st_mode):
        kind = 'directory'
    else:
        kind = 'file'
    out += '%s <type>%s</type>\n' % (p, kind)
    out += '%s <name>%s</name>\n' % (p, item['name'])
    if not item['packed']:
        for kid in reversed(item['kids']):
            out += emit(kid, indent + 1)
    return out + '%s</file>\n' % p

top = [i for i in items if os.path.dirname(i['path']) == d]
want = ('<?xml version="1.0" encoding="UTF-8"?>\n<xar>\n <toc>\n'
        '  <creation-time>2023-11-14T22:13:20Z</creation-time>\n'
        '  <checksum style="sha1">\n   <offset>0</offset>\n'
        '   <size>20</size>\n  </checksum>\n' +
        ''.join(emit(i, 2) for i in reversed(top)) + ' </toc>\n</xar>\n')
assert toc.decode() == want, (toc.decode(), want)
assert heap[20:] == b''.join(blobs)
)",
                     {dir, package});
}
