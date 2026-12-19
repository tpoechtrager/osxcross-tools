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

// libFuzzer target for the whole tool (see fuzz.cpp for the others): the input
// is written to a file and processed as an .xip, .aea, .dmg or Command Line
// Tools image, whichever its bytes look like, as the program does. Inputs of
// even size only list the SDKs; the others also write the tarballs (into a
// directory that is emptied again). Errors in the input are fine; crashes,
// hangs and sanitizer reports are not.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <unistd.h>

#include "common/base/util/file.h"
#include "extract/report.h"
#include "extract/run.h"

namespace {

std::string scratchDirectory() {
  const char *tmp = getenv("TMPDIR");
  std::string dir = (tmp != nullptr && *tmp != 0) ? tmp : "/tmp";
  dir += "/xc-sdk-gen-fuzz-" + std::to_string(getpid());
  util::makeDirectories(dir);
  return dir;
}

} // unnamed namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static const std::string dir = scratchDirectory();
  const std::string input = dir + "/input";
  const std::string output = dir + "/out";

  if (!util::writeFile(input, std::vector<uint8_t>(data, data + size)))
    return 0;

  extract::RunOptions options;
  options.platforms.push_back("MacOSX");
  options.extract.outputDir = output;
  options.extract.jobs = 2;
  options.extract.level = 0;
  options.force = true;
  options.list = (size & 1) == 0;
  std::ostringstream out, err;
  extract::Reporter report(err, extract::QUIET, false);
  std::string error;
  extract::processInput(input, options, out, report, error);
  util::removeTree(output);
  return 0;
}
