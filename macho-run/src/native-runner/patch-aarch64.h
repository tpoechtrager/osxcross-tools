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

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_PATCH_AARCH64_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_PATCH_AARCH64_H

/* Replaces instructions that the CPU lacks in the text of the program, so that
 * only the first executions of each raise SIGILL. Used by the signal handlers
 * of the helper.
 *
 * An instruction that has one with the same operands in ARMv8.0 becomes that
 * one. LSE and RCpc2 become a branch to a stub that does the work. Stubs lie in
 * areas that the loader keeps free near the text of each image. Only the ranges
 * of text that the loader has announced are changed: pages of files that no
 * other process shares.
 *
 * The program must not see that it runs in a stub: a handler that uses the
 * registers of the program calls patch_leave() first. */

#include "emulate-aarch64.h"

/* For MACHO_RUN_INSN_COUNTS of the loader, which maps the counters too. */
enum patch_event {
  /* a SIGILL of an instruction that another thread has replaced meanwhile */
  PATCH_RETRIED,
  PATCH_REWOUND, /* a signal in a stub: the instruction starts again */
  /* a signal in a stub: the handler has done the rest of the instruction */
  PATCH_FINISHED,
  /* a fault in a stub, which goes on as a SIGILL of the original instruction */
  PATCH_FAULTED,
  PATCH_NO_STUB, /* emulated, because the stub area is full or out of reach */
  PATCH_EVENTS
};

struct patch_counters {
  uint64_t emulated[64], patched[64]; /* by enum a64_kind */
  uint64_t events[PATCH_EVENTS];
};

/* Held for each change of the mappings of the program and for a fork
 * (messages.c, threads.c), and by the functions below that do not say
 * otherwise. SIGALRM must be blocked. */
void patch_lock(void);
void patch_unlock(void);
/* in the child of a fork, whose copy of the lock is taken */
void patch_unlock_child(void);

/* The caller holds the lock: [TEXT, TEXT + SIZE) may be changed, with stubs in
 * [AREA, AREA + AREA_SIZE), which is mapped here unless an earlier call has
 * done it. Does nothing if that fails or a table is full. */
void patch_add_text(uint64_t text, uint64_t size, uint64_t area,
                    uint64_t area_size);

/* The caller holds the lock: the mapping of [START, START + SIZE) changes.
 * REMAPPED: other memory is there from now on, or none. Otherwise only the
 * protection changes. */
void patch_forget(uint64_t start, uint64_t size, int remapped);

/* Whether the instruction at PC should be replaced: it was emulated before. To
 * replace one costs as much as to emulate it a few times, and many are executed
 * only once. Needs no lock. */
int patch_seen(uint64_t pc);

/* The instruction INSN at PC has raised SIGILL and was emulated: replace it, if
 * that is possible. */
void patch_insn(uint32_t insn, uint64_t pc);

/* INSN, read at PC after a SIGILL, is not one that is emulated. Returns 1 if
 * this file has written it: another thread has raised the SIGILL with the
 * instruction that was there before, and the program can go on at PC. */
int patch_replaced(uint32_t insn, uint64_t pc);

/* PC is the first word of a stub, which is the instruction that the stub stands
 * for: returns 1 with that and its address. */
int patch_original(uint64_t pc, uint32_t *insn, uint64_t *site);

enum patch_left {
  PATCH_OUTSIDE, /* not in a stub: nothing has changed */
  /* the registers are those before the instruction, *PC is its address */
  PATCH_BEFORE,
  PATCH_BEHIND /* those after it, *PC is the address of the next one */
};

/* Takes the interrupted program out of a stub. X: x0 ... x30, sp. FAULT: it was
 * interrupted by a fault of the stub itself. Then PATCH_BEFORE sets *PC to the
 * first word of the stub. */
enum patch_left patch_leave(uint64_t *x, uint64_t *pc, uint64_t *pstate,
                            int fault);

extern struct patch_counters *patch_counters;

static inline void patch_count(uint64_t *counter) {
  __atomic_add_fetch(counter, 1, __ATOMIC_RELAXED);
}

/* For the tests: the word that replaces INSN without a stub or 0, and whether
 * there is a stub for it. */
uint32_t patch_direct(uint32_t insn);
int patch_has_stub(uint32_t insn);

/* A stub. The first word raises SIGILL and leads to the emulation of the
 * instruction, see on_fault() in faults.c. On a chip with different cores some
 * may have the instruction: they execute it and take the branch behind it. */
#define STUB_CODE 16
struct patch_stub {
  /* the original instruction, a branch to the one behind it */
  uint32_t insn, next;
  /* the index in CODE of the instruction behind the access; LSE: cbnz behind
   * the store */
  uint8_t commit;
  /* from and up to these, scratch[2] has NZCV of the program; 0: nowhere */
  uint8_t flags_from, flags_to;
  uint8_t branch; /* the index of the branch at the end */
  /* LSE: registers that the stub saves and uses, see build_lse() */
  uint8_t scratch[4];
  uint32_t code[STUB_CODE];
};

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_PATCH_AARCH64_H
