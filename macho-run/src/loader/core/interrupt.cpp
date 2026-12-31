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

#include "debugger/gdb-stub.h"
#include "machine.h"
#include "signals/signals.h"
#include "syscalls/syscalls.h"

// Unicorn reports x86 vector numbers and ARM exception indices separately.
enum ArmException {
  UNDEFINED_INSTRUCTION = 1,
  SUPERVISOR_CALL = 2,
  DATA_ABORT = 4,
  BREAKPOINT = 7
};

enum X86Vector {
  DIVIDE_ERROR = 0,
  DEBUG_BREAK = 3,
  VALUE_TOO_LARGE = 4,
  BOUNDS = 5,
  INVALID_OPCODE = 6,
  PROTECTION_FAULT = 13,
  PAGE_FAULT = 14
};

void Machine::interrupt(int intno) {
  // int $0x80 of macho-runtime/syscalls/sys-i386.S
  if (ai->kind == ARCH_I386 && intno == 0x80) {
    calls->dispatch();
    return;
  }

  if (ai->x86) { // the vector number is INTNO

    static const struct {
      int n;
      const char *t;
    } Names[] = {{DIVIDE_ERROR, "divide error"},
                 {DEBUG_BREAK, "breakpoint instruction"},
                 {VALUE_TOO_LARGE, "overflow"},
                 {BOUNDS, "bound range exceeded"},
                 {INVALID_OPCODE, "undefined instruction"},
                 {PROTECTION_FAULT, "general protection fault"},
                 {PAGE_FAULT, "page fault"}};

    std::string what = fmt("exception %d", intno);

    for (auto &x : Names)
      if (x.n == intno)
        what = x.t;

    // The signal that Darwin sends: SIGFPE (FPE_INTDIV), SIGTRAP (TRAP_BRKPT),
    // SIGILL (ILL_ILLOPC), SIGSEGV.
    Fault f = {intno == INVALID_OPCODE ? EXIT_UNDEFINED : EXIT_OTHER_EXCEPTION,
               what};
    f.addr = reg(Reg::PC);

    if (intno == DIVIDE_ERROR) {
      f.sig = 8;
      f.sigCode = 7;
    } else if (intno == DEBUG_BREAK) {
      f.sig = 5;
      f.sigCode = 1;
    } else if (intno == INVALID_OPCODE) {
      f.sig = 4;
      f.sigCode = 1;
    } else if (intno == PROTECTION_FAULT) {
      f.sig = 11;
      f.addr = 0;
    }

    if (!f.sig)
      throw Fail(f.code, what + ", " + where());

    if (!gdb || !gdb->faultLater(f)) {
      // the hook cannot change the registers: the run stops and the loop
      // delivers it
      sigs->faultLater(f);
    }

    return;
  }

  if (intno == BREAKPOINT || (intno == UNDEFINED_INSTRUCTION && ai->a64)) {
    Fault f = {intno == BREAKPOINT ? EXIT_OTHER_EXCEPTION : EXIT_UNDEFINED,
               intno == BREAKPOINT ? "breakpoint instruction"
                                   : "undefined instruction"};
    uint32_t insn = 0;

    // Clang's check after an authentication (-fptrauth-auth-traps): brk #0xc470
    // + key.
    if (intno == BREAKPOINT && arm64e() && mem().read(reg(Reg::PC), &insn, 4) &&
        (insn & ~(3u << 5)) == 0xd4388e00) {
      static const char *const Keys[] = {"IA", "IB", "DA", "DB"};
      f.text =
          std::string("pointer authentication failed: wrong signature (key ") +
          Keys[insn >> 5 & 3] + "), breakpoint instruction";
    }

    f.sig = intno == BREAKPOINT ? 5 : 4;
    f.sigCode = 1;
    f.addr = reg(Reg::PC) & ~1ull;

    if (!gdb || !gdb->faultLater(f))
      sigs->faultLater(f);

    return;
  }

  if (intno == DATA_ABORT) {
    throw Fail(
        EXIT_ALIGN_FAULT,
        std::string("data abort (alignment fault of ") +
            (ai->a64 ? "an exclusive or ordered access" : "ldrexd or strexd") +
            "), " + where());
  }

  if (intno != SUPERVISOR_CALL) {
    throw Fail(EXIT_OTHER_EXCEPTION,
               fmt("unexpected exception %d, %s", intno, where().c_str()));
  }

  calls->dispatch();
}
