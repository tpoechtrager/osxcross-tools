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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#include "harness/run-notarytool.h"

#include <sstream>

namespace harness {

Result runNotarytool(const std::vector<std::string> &args,
                     const program::Environment &environment) {
  Result result;
  std::ostringstream out, err;
  result.status = program::run(args, out, err, environment);
  result.out = out.str();
  result.err = err.str();
  return result;
}

} // namespace harness
