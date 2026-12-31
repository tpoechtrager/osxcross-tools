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

#ifndef OSXCROSS_MACHO_RUN_CPU_HOST_FEATURES_H
#define OSXCROSS_MACHO_RUN_CPU_HOST_FEATURES_H

// What the CPU of the host supports, for the choice of the mode and the
// messages of the native mode.

#include "guest/arch.h"
#include <cstdint>
#include <string>
#include <vector>

// The native mode of this build of macho-run runs programs of ARCH. A 32-bit
// build runs 32-bit programs only, also on a 64-bit kernel: it cannot hold the
// addresses of a 64-bit program.
bool nativeHostRuns(ArchKind arch);

// The host has the 32-bit ARM instruction set (AArch32), pointer authentication
// (FEAT_PAuth).
bool hostHasAarch32();
bool hostHasPauth();

// The features that arm64 code for Apple's platforms may use and the host
// lacks, in a fixed order. The helper of the native mode emulates their
// instructions. Empty unless the host is aarch64 Linux.
std::vector<std::string> missingArm64Features();
// The same for x86_64h code (Haswell). Empty unless the host is x86 Linux.
std::vector<std::string> missingHaswellFeatures();
// The native mode runs x86_64h code: an x86_64 host that lacks none of these
// features.
bool nativeHostRunsHaswell();

// "A, B and C".
std::string listFeatures(const std::vector<std::string> &names);

// What an x86_64 or i386 instruction that faults with SIGILL needs, from its
// first bytes: a name from missingHaswellFeatures(), "AVX-512" or "" if
// unknown.
std::string x86Feature(const uint8_t *insn,
                       const std::vector<std::string> &missing);

#endif // OSXCROSS_MACHO_RUN_CPU_HOST_FEATURES_H
