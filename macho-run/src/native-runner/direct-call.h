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

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_DIRECT_CALL_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_DIRECT_CALL_H

/* A call to the loader without SIGSYS and the socket (x86_64 with real
 * threads): the places in the record of a thread (struct shared in helper.c,
 * Shared in src/loader/cpu/native/native.h) that mrun_direct_call in
 * helper-x86_64.S and NativeCpu use. This file is also included by the
 * assembler.
 *
 * The program posts a call only while the loader looks at the record, and
 * nobody ever sleeps on these words. In all other cases the exchange goes
 * through the socket. LISTENING is 1 while the loader looks. The program clears
 * it to post a call, the loader to stop looking, both with an atomic
 * instruction that says who was first.
 *
 * ANSWER is written once by each call. The loader sets RESULT when only the
 * result register changes. It sets SOCKET when it has more to say (a signal
 * handler, other registers, new mappings). The program sets SOCKET when it does
 * not want to look any longer. After SOCKET, the rest of the exchange has the
 * messages that a call through SIGSYS has. */

/* struct shared.mask: %gs:-8 of the program points to it */
#define DIRECT_MASK 16
#define DIRECT_LISTENING 256 /* u32 */
/* the register block of the call: 18 words of 64 bits */
#define DIRECT_ASK 264
#define DIRECT_ANSWER 448   /* u32, in another cache line than the call */
#define DIRECT_RESULT 456   /* u64 */
#define DIRECT_ANSWERED 464 /* u32: calls that ended with RESULT, for tests */
#define DIRECT_MOVED 468    /* u32: calls that ended with SOCKET, for tests */

#define DIRECT_WAIT 0
#define DIRECT_DONE 1
#define DIRECT_SOCKET 2

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_DIRECT_CALL_H
