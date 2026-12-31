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

#ifndef OSXCROSS_MACHO_RUN_CPU_UNICORN_ALIGNMENT_H
#define OSXCROSS_MACHO_RUN_CPU_UNICORN_ALIGNMENT_H

#include <cstdint>

int needsAlignment64(uint32_t insn);
int needsAlignment32(const uint8_t *b, bool thumb, int &hint, int &rn);

#endif // OSXCROSS_MACHO_RUN_CPU_UNICORN_ALIGNMENT_H
