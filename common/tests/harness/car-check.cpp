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

#include "common/tests/harness/car-check.h"

#include <vector>

#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace harness {
namespace {

CarCheck check(const util::Bytes &file, bool onlyBom) {
  const std::string path = ut::tmpDir() + "/check.car";
  if (!ut::writeFile(path, std::string(file.begin(), file.end())))
    FAIL("cannot write " + path);
  std::vector<std::string> command = {
      requirePython(), "-I", UT_COMMON_DIR "/tests/scripts/car-check.py",
      "--own", path};
  if (onlyBom)
    command.push_back("--bom");
  const ut::RunResult result = ut::runProcess(command, {"PATH=/usr/bin:/bin"});

  CarCheck answer;
  answer.listing = result.out;
  if (result.exitCode == 0)
    return answer;
  const std::string prefix = "car-check: ";
  if (result.exitCode != 1 || result.err.compare(0, prefix.size(), prefix) ||
      result.err.back() != '\n')
    FAIL("car-check.py failed:\n" + result.err);
  answer.error =
      result.err.substr(prefix.size(), result.err.size() - prefix.size() - 1);
  return answer;
}

} // unnamed namespace

CarCheck checkCar(const util::Bytes &file) {
  return check(file, /*onlyBom=*/false);
}

CarCheck checkCarBom(const util::Bytes &file) {
  return check(file, /*onlyBom=*/true);
}

} // namespace harness
