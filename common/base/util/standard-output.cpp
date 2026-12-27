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

#include "common/base/util/standard-output.h"

#include <cstdio>
#include <iostream>

namespace util {

int finishStandardOutput(const char *tool, int status) {
  std::cout.flush();
  const bool flushed = fflush(stdout) == 0;

  // Both keep a failure of an earlier write.
  if (std::cout && flushed && !ferror(stdout))
    return status;

  std::cerr << tool << ": cannot write the output" << std::endl;
  return status ? status : 1;
}

} // namespace util
