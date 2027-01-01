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

// The runs with green threads under dynarmic.
#include "dynarmic.h"

namespace dynarmic {
// After the end of a time slice inside the C library (keepRunningIn).
const unsigned MaxSteps = 4096;

void DynarmicCpu::stop() {
  // exit or abort of a thread: the program ends, and all its threads with it
  if (real) {
    ended = exited = true;
    wakeAll();
    return;
  }

  ending = true;
  mainThread.jit().HaltExecution(HaltReason::UserDefined1);
}

bool DynarmicCpu::keepRunningIn(uint64_t lo, uint64_t hi) {
  keepLo = lo;
  keepHi = hi;
  return true;
}

bool DynarmicCpu::run(uint64_t start, uint64_t until, uint64_t timeoutUs,
                      uint64_t count, Fault &f) {
  const uint64_t deadline = timeoutUs ? nowNs() + timeoutUs * 1000 : ~0ull;
  A64::Jit &jit = mainThread.jit();
  std::optional<Fault> &fault = mainThread.fault;

  ending = false;
  fault.reset();
  pending.reset();
  instructionsLeft = count ? count : ~0ull;
  jit.SetPC(start);

  for (unsigned steps = 0; !ending && !kicked.exchange(false) &&
                           jit.GetPC() != until && nowNs() < deadline;) {
    if (instructionsLeft && count != 1) {
      jit.Run();
    } else if (instructionsLeft) {
      instructionsLeft = 0;
      jit.Step();
    } else if (count != 1 && jit.GetPC() >= keepLo && jit.GetPC() < keepHi) {
      // A run ends at the end of a block, and the blocks that call the library
      // end inside it: look at every instruction. Let a call that takes longer
      // run on for a while.
      if (++steps % MaxSteps)
        jit.Step();
      else
        instructionsLeft = MaxSteps;
    } else {
      break;
    }

    if (pending) {
      std::unique_ptr<Fail> p = std::move(pending);
      throw *p;
    }

    if (fault) {
      f = *fault;
      fault.reset();
      firstOfPair(f);
      return false;
    }
  }

  return true;
}
} // namespace dynarmic
