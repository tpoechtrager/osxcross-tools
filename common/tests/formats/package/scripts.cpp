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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/


#include "common/formats/package/scripts.h"

#include <sys/stat.h>
#include <unistd.h>

#include "common/base/util/bytes.h"
#include "common/formats/package/cpio-entries.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

void collect(const std::string &root, package::Tree &tree) {
  std::string refusal, error;
  REQUIRE(package::collectTree(root, package::TreeRules(), tree, refusal,
                               error));
}

std::string makeFolder(const std::string &name) {
  const std::string root = ut::tmpDir() + "/" + name;
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root + "/s/sub"));
  REQUIRE(ut::writeFile(root + "/s/postinstall", "#!/bin/sh\n"));
  REQUIRE(ut::writeFile(root + "/s/sub/a", std::string(3000000, 'a')));
  REQUIRE(!link((root + "/s/sub/a").c_str(), (root + "/s/sub/b").c_str()));
  REQUIRE(ut::makeSymlink("sub/a", root + "/s/link"));
  REQUIRE(ut::writeFile(root + "/z", "outside"));
  REQUIRE(!chmod((root + "/s/postinstall").c_str(), 0755));
  return root;
}

} // unnamed namespace

TEST("a Scripts archive has a folder with owner 0 and the links") {
  const std::string root = makeFolder("package-scripts");
  package::Tree tree;
  collect(root, tree);
  REQUIRE(tree.entries[1].name == "s");
  std::vector<uint8_t> packed;
  std::string error;
  REQUIRE(package::packScripts(tree, 1, packed, error));
  const std::string path = ut::tmpDir() + "/scripts.gz";
  REQUIRE(ut::writeFile(path, util::toString(packed)));
  harness::runPython(R"(
import sys, zlib
z = zlib.decompressobj(31)
raw = z.decompress(open(sys.argv[1], 'rb').read())
assert z.eof and not z.unused_data
assert len(raw) % 512 == 0
entries, at = [], 0
while True:
    fields, o = [], at + 6
    for width in (6, 6, 6, 6, 6, 6, 6, 11, 6, 11):
        fields.append(int(raw[o:o + width], 8))
        o += width
    name = raw[at + 76:at + 76 + fields[8] - 1].decode()
    data = raw[at + 76 + fields[8]:at + 76 + fields[8] + fields[9]]
    at += 76 + fields[8] + fields[9]
    if name == 'TRAILER!!!':
        break
    entries.append((name, fields[1], '%o' % fields[2], fields[3], fields[4],
                    fields[5], data))
assert [e[0] for e in entries] == [
    '.', './link', './postinstall', './sub', './sub/a', './sub/b'], entries
by = {e[0]: e for e in entries}
assert all(e[3] == 0 and e[4] == 0 for e in entries)
assert by['.'][5] == 5 and by['./sub'][5] == 4
assert by['./link'][2] == '120755' and by['./link'][6] == b'sub/a'
assert by['./postinstall'][2] == '100755'
assert by['./sub/a'][1] == by['./sub/b'][1]
assert by['./sub/a'][5] == 2
assert by['./sub/a'][6] == by['./sub/b'][6] == b'a' * 3000000
)",
                     {path});
}

TEST("a file that changes while it is packed is an error") {
  const std::string root = makeFolder("package-scripts-changed");
  package::Tree tree;
  collect(root, tree);
  REQUIRE(ut::writeFile(root + "/s/postinstall", "#!/bin/sh\nexit 0\n"));
  std::vector<uint8_t> packed;
  std::string error;
  CHECK(!package::packScripts(tree, 1, packed, error));
  CHECK_EQ(error, "'s/postinstall' changed while it was packed");
}

TEST("entries with data and links number their inodes") {
  const std::string root = makeFolder("package-cpio-entries");
  package::Tree tree;
  collect(root, tree);
  compress::MemorySink plain, observed;
  archive::CpioWriter cpio(plain);
  package::CpioEntries entries(cpio, tree);
  std::string error;

  for (size_t i = 0; i < tree.entries.size(); ++i) {
    archive::CpioEntry header;
    header.name = "x" + std::to_string(i);
    REQUIRE(entries.add(i, header, 1, &observed, error));
  }

  // Without more names than one, each entry has an inode of its own.
  CHECK_EQ(entries.getNextInode(), tree.entries.size());
  // The bytes of the regular files, the symbolic link's target not included.
  CHECK_EQ(observed.bytes.size(), 10u + 3000000u + 3000000u + 7u);
}

TEST("a message names a path on one line and in ASCII") {
  CHECK_EQ(package::printablePath("a\nb/\xc3\xa9"), "a\\x0ab/\\xc3\\xa9");
}
