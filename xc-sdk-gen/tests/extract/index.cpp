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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

// What the index refuses, fed to its handler entry by entry.

#include "extract/index.h"

#include "test-framework/test.h"

namespace {

const std::string Toolchain =
    "Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/";
const std::string Sdk = "Xcode.app/Contents/Developer/Platforms/"
                        "MacOSX.platform/Developer/SDKs/MacOSX.sdk";

struct Fed {
  Fed() : builder(prepare(index), error) {}

  static extract::Index &prepare(extract::Index &index) {
    archive::PbzxChunk chunk;
    chunk.size = uint64_t(1) << 40;
    index.chunks.push_back(chunk);
    index.firstHeader.assign(1, extract::NoHeader);
    index.masks.assign(1, 0);
    return index;
  }

  // Returns false if the index refuses the entry.
  bool add(const std::string &name, uint32_t mode, uint64_t size,
           uint64_t inode, unsigned links) {
    archive::CpioEntry e;
    e.name = name;
    e.mode = mode;
    e.size = size;
    e.ino = inode;
    e.nlink = links;
    e.headerOffset = offset;
    e.dataOffset = offset + 1;
    offset += 2;
    builder.handler().entry(e);
    return !builder.hasFailed();
  }

  extract::Index index;
  std::string error;
  extract::IndexBuilder builder;
  uint64_t offset = 0;
};

const uint32_t Regular = 0100644;
const uint32_t Directory = 040755;

} // unnamed namespace

TEST("the index refuses an SDK whose entries come before its directory") {
  Fed fed;
  CHECK(fed.add(Sdk + "/usr/include/a.h", Regular, 1, 1, 1));
  CHECK(!fed.add(Sdk, Directory, 0, 2, 2));
  CHECK_EQ(fed.error, "entries of MacOSX.sdk come before its directory");

  Fed inOrder;
  CHECK(inOrder.add(Sdk, Directory, 0, 2, 2));
  CHECK(inOrder.add(Sdk + "/usr/include/a.h", Regular, 1, 1, 1));
}

TEST("a hard link in the toolchain counts with the size of its file") {
  Fed fed;
  CHECK(fed.add("Xcode.app/big", Regular, extract::MaxToolchainBytes + 1, 1,
                2));
  CHECK(!fed.add(Toolchain + "usr/include/c++/v1/big", Regular, 0, 1, 2));
  CHECK_EQ(fed.error,
           "the toolchain files for the SDKs are larger than expected");
}

TEST("the index limits the number of hard-linked files") {
  Fed fed;

  for (size_t i = 0; i < extract::MaxLinkGroups; i++)
    REQUIRE(fed.add("Xcode.app/file", Regular, 0, i, 2));

  CHECK(fed.add("Xcode.app/again", Regular, 0, 0, 2));
  CHECK(!fed.add("Xcode.app/one-more", Regular, 0, extract::MaxLinkGroups, 2));
  CHECK_EQ(fed.error, "more hard-linked files than this tool handles");
}

TEST("the index limits the number of hard links in the SDKs") {
  Fed fed;
  REQUIRE(fed.add(Sdk, Directory, 0, 2, 2));
  REQUIRE(fed.add(Sdk + "/a", Regular, 0, 1, 2));

  for (size_t i = 0; i < extract::MaxLinkedNames; i++)
    REQUIRE(fed.add(Sdk + "/b", Regular, 0, 1, 2));

  CHECK(!fed.add(Sdk + "/c", Regular, 0, 1, 2));
  CHECK_EQ(fed.error, "more hard links in the SDKs than this tool handles");
}
