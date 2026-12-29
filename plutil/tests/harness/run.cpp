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
 *  exception for OpenSSL; see plutil/COPYING.                          *
 ***********************************************************************/

#include "harness/run.h"

#include <sstream>

#include "program/program.h"

namespace harness {

Result runTool(const std::vector<std::string> &args,
               const std::string &input) {
  Result result;
  std::istringstream in(input);
  std::ostringstream out, err;
  result.status = program::run(args, in, out, err);
  result.out = out.str();
  result.err = err.str();
  return result;
}

} // namespace harness
