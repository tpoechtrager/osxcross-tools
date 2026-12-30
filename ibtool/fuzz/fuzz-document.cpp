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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// libFuzzer target of the whole compilation: parsing a XIB or storyboard and
// writing its NIBs in memory, for an old and a new deployment target.

#include <cstddef>
#include <cstdint>

#include "appkit/compile.h"

namespace {

void compile(const util::Bytes &data, const target::Version &version,
             bool localized) {
  document::Problems problems;
  document::Document document;
  if (!document.parse(data, problems))
    return;
  target::Target target;
  target.deployment = target.runtime = version;
  target.localized = localized;
  nib::Result result;
  if (appkit::compile(document, target, result, problems))
    document.reportUnread(problems);
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming): the name libFuzzer calls
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  const util::Bytes bytes(data, data + size);
  compile(bytes, target::Version(10, 13), false);
  compile(bytes, target::Version(15, 0), true);
  return 0;
}
