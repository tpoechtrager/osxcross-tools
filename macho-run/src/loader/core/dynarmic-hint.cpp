/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#include "core/dynarmic-hint.h"
#include "cpu/cpu.h"
#include "support/color.h"

#if HAVE_DYNARMIC
std::string dynarmicHint(const Options &o, const char *lead) {
  const color::Style style;

  return std::string(lead) + " dynarmic " + dynarmicCommit().substr(0, 8) +
         " (experimental). If it crashes or gives wrong results, try " +
         style.option(o.binfmt ? "MACHO_RUN_UNICORN=1" : "--unicorn") + ".";
}
#endif
