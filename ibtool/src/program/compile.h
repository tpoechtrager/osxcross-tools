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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_PROGRAM_COMPILE_H
#define OSXCROSS_IBTOOL_PROGRAM_COMPILE_H

// The two things that ibtool does: compile a document and link storyboards.

#include "document/problems.h"
#include "program/messages.h"
#include "program/options.h"

namespace program {

// Writes the products of the run, or nothing. The reasons go into 'messages'.
void compileDocument(const Options &options, Messages &messages);
void linkStoryboards(const Options &options, Messages &messages);

// What the compiler of a platform returned: a failure without a reason is a
// problem of its own, so that nothing is written.
bool takeOutcome(bool compiled, document::Problems &problems);

// Removes the products that an earlier run may have left.
void removeProducts(const Options &options);

} // namespace program

#endif // OSXCROSS_IBTOOL_PROGRAM_COMPILE_H
