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

#ifndef OSXCROSS_MACHO_RUN_MACHO_FILE_H
#define OSXCROSS_MACHO_RUN_MACHO_FILE_H

// Reading Mach-O files and choosing the slice of a fat file.

#include "cpu/memory.h"

// The bytes of the image of PATH. A fat file gives its x86_64 slice if X86 is
// set, its i386 slice if I386 is set, its arm64 slice (else its arm64e slice)
// if ARM64 is set, else its 32-bit slice (WANT is the preferred ARM subtype);
// the i386 slice comes last in every other choice. An x86_64h slice is taken
// with HASWELL, else only if the file has neither x86_64 nor i386. Empty if the
// file has no suitable slice.
Bytes readImage(const std::string &path, int want, bool arm64, bool x86 = false,
                bool i386 = false, bool haswell = false);
// The slice NAME (armv7, arm64, x86_64h, ...) of PATH; fails if the file has
// none.
Bytes readArchImage(const std::string &path, const std::string &name);
// nullptr if NAME is no architecture
const char *archCpuModel(const std::string &name);
// "armv7, arm64", for messages
std::string imageArchs(const std::string &path);
// the architecture of a thin file
std::string sliceArch(const Bytes &image);
// The slice of the dylib PATH for a program of CPU type CPU and subtype SUB, as
// dyld picks it: the CPU type of the program, and for 32-bit ARM the best
// subtype that the processor (subtype WANT) runs. An x86_64 program gets the
// x86_64h slice if HASWELL is set, like dyld on a Haswell Mac. A thin file is
// returned as it is; fails if a fat file has no such slice.
Bytes readDylibImage(const std::string &path, uint32_t cpu, uint32_t sub,
                     int want, bool haswell = false);
bool imageIs64(const Bytes &d);     // thin arm64 or arm64e
bool imageIsArm64e(const Bytes &d); // thin arm64e
bool imageIsX86(const Bytes &d);    // thin x86_64
bool imageIsA32(const Bytes &d);    // thin arm64_32
bool imageIsI386(const Bytes &d);   // thin i386
bool isDynamic(const Bytes &d);

// The processor name for the program PATH (the CPU subtype of a thin file):
// "max" for arm64, else a7, a8... With NATIVE, a universal binary gets the
// processor of the host, so that its slice runs.
std::string defaultCpu(const std::string &path, bool native = false);

// Reads of PATH use the descriptor FD instead of opening the file. Needed for a
// program that the kernel opened for us (binfmt_misc flag O) and that the user
// may execute but not read.
void useOpenedProgram(const std::string &path, int fd);

#endif // OSXCROSS_MACHO_RUN_MACHO_FILE_H
