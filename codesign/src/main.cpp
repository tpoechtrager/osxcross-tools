/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "common/base/platform/platform.h"
#include "common/base/util/standard-output.h"
#include "program/codesign.h"

int main(int argc, char **argv) {
  platform::initialize(argc, argv);
  return util::finishStandardOutput("codesign", program::codesign(argc, argv));
}
