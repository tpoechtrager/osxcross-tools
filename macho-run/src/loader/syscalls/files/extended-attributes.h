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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_FILES_EXTENDED_ATTRIBUTES_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_FILES_EXTENDED_ATTRIBUTES_H

// Extended attributes of files of the host.

#include <cstdint>

class Descriptors;
class Machine;

#ifdef __linux__
// getxattr, setxattr, removexattr and listxattr: the operation 'op' of
// Call::Extras with the eight words 'a'. A negative result is -errno of Darwin.
int64_t xattrCall(Machine &machine, Descriptors &descriptors, uint64_t op,
                  const uint64_t *a);
#endif

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_FILES_EXTENDED_ATTRIBUTES_H
