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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "compile/context.h"
#include "harness/catalog.h"
#include "test-framework/test.h"

using harness::path;
using harness::write;

TEST("the files of all sets have a limit together") {
  write("s/f", "ab");
  const program::Options options;
  report::Report report;
  const std::vector<std::string> catalogs = {path("")};
  compile::Context context(options, report, catalogs, image::CAR_MACOS);
  resources::CatalogSet set;
  set.folder = path("s");
  resources::CatalogEntry entry;
  entry.filename = "f";

  util::Bytes data;
  context.bytesRead = compile::MaxTotalSize - 2;
  CHECK(context.readFile(set, entry, data));
  context.bytesRead = compile::MaxTotalSize - 1;
  CHECK(!context.readFile(set, entry, data));
  CHECK(report.failed());
}
