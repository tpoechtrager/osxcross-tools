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

#include "common/base/util/build-info.h"

#include "test-framework/test.h"

namespace {

const char *const Commit = "0123456789abcdef0123456789abcdef01234567";

} // unnamed namespace

TEST("formatBuildInfo writes the short commit and the link to it") {
  const util::BuildInfo info = {Commit, false, "2000-01-02"};
  CHECK_EQ(util::formatBuildInfo("xc-unpack", info),
           "OSXCross xc-unpack 01234567 (built 2000-01-02)\n"
           "https://github.com/tpoechtrager/osxcross-tools/commit/"
           "0123456789abcdef0123456789abcdef01234567\n");
}

TEST("formatBuildInfo marks local changes") {
  const util::BuildInfo info = {Commit, true, "2000-01-02"};
  CHECK_CONTAINS(util::formatBuildInfo("codesign", info),
                 "OSXCross codesign 01234567 (modified; built 2000-01-02)\n");
}

TEST("formatBuildInfo has no link without a commit") {
  const util::BuildInfo info = {"", false, "2000-01-02"};
  CHECK_EQ(util::formatBuildInfo("pkgutil", info),
           "OSXCross pkgutil unknown commit (built 2000-01-02)\n");
}

TEST("formatBuildInfo of a program without build information") {
  CHECK_EQ(util::formatBuildInfo("productsign"),
           "OSXCross productsign unknown commit (built unknown)\n");
}

TEST("getShortCommit gives the commit as --version shows it") {
  const util::BuildInfo info = {Commit, true, "2000-01-02"};
  CHECK_EQ(util::getShortCommit(info), "01234567");
  CHECK_EQ(util::getShortCommit(), "unknown");
}
