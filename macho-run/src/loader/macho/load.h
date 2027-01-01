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

#ifndef OSXCROSS_MACHO_RUN_MACHO_LOAD_H
#define OSXCROSS_MACHO_RUN_MACHO_LOAD_H

// Mapping an image and making room for stubs.

#include "cpu/memory.h"

// Tells MEM where the code of the image D is, which is mapped and has its final
// contents (Memory::codeAdded).
void codeLoaded(Memory &mem, const Bytes &d, uint64_t slide);
// The lowest address that the image needs at its linked address: its lowest
// segment (without __PAGEZERO), or ~0 for a dyld-linked PIE image, which the
// loader can move.
uint64_t fixedLowest(const Bytes &d);
// The end of the highest of those segments, or 0.
uint64_t fixedHighest(const Bytes &d);

// MEM_R, MEM_W and MEM_X for the VM_PROT_* bits of a segment.
int segmentProtection(int initprot);

// Map a static image and return its entry point. BITS is 32 or 64.
uint64_t loadMacho(Memory &mem, const Bytes &d, const std::string &path,
                   int bits);
// Fails when segment SEG of SIZE bytes at ADDR lies outside what the runner can
// map (Memory::lowestAddress, Memory::highestAddress).
void checkAddress(Memory &mem, uint64_t addr, uint64_t size,
                  const std::string &path, const std::string &seg);
// The size of the area for stubs that the runner wants for the text of the
// image D (Memory::stubSize), 0: none.
uint64_t stubSizeOf(const Memory &mem, const Bytes &d);
// The address of a free area of SIZE bytes near the program, whose segments are
// from LO to HI, 0: none.
uint64_t findStubs(Memory &mem, uint64_t lo, uint64_t hi, uint64_t size);
// Memory::patchText for the image D of a dyld-linked program, slid by SLIDE.
// The segments must have their final protection.
void patchImage(Memory &mem, const Bytes &d, uint64_t slide, uint64_t stubs,
                uint64_t stubSize);
// loadMacho with the BITS that the CPU type of D needs.
uint64_t loadImage(Memory &mem, const Bytes &d, const std::string &path);

#endif // OSXCROSS_MACHO_RUN_MACHO_LOAD_H
