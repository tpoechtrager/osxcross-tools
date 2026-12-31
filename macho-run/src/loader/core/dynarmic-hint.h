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

#ifndef OSXCROSS_MACHO_RUN_CORE_DYNARMIC_HINT_H
#define OSXCROSS_MACHO_RUN_CORE_DYNARMIC_HINT_H

// The message that dynarmic is in use, which the choice of the mode writes and
// the end of a run repeats after a failure.

#include "core/options.h"
#include <string>

#if HAVE_DYNARMIC
// The message about a program that was given to dynarmic, styled: LEAD
// ("running in", ...), the backend and what to try if it does not work.
std::string dynarmicHint(const Options &o, const char *lead);
#endif

#endif // OSXCROSS_MACHO_RUN_CORE_DYNARMIC_HINT_H
