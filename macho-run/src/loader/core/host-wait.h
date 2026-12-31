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

#ifndef OSXCROSS_MACHO_RUN_CORE_HOST_WAIT_H
#define OSXCROSS_MACHO_RUN_CORE_HOST_WAIT_H

#include "core/machine.h"

// What a host call without the lock of the loader needs: the scope in which it
// waits, and the memory of the program that it uses meanwhile.

// Around a wait in the host, in the thread of the loader that makes it. With
// real threads it releases the lock of the loader state, and the end of the
// scope takes the lock again. On a worker of green threads (CallWorkers) it
// gives the turn back, so that the other threads of the program run, and waits
// for the turn at the end. On the thread that runs green threads, the program
// waits with it. Without 'prompt', the native runner also watches from now on
// whether the process of the program ends (Cpu::watchProgram), because the call
// may never return; 'prompt' is for a call that may take long but waits for no
// other process.
//
// The code in the scope must not use the state of the loader.
struct HostWait {
  explicit HostWait(Machine &machine, bool prompt = false) : machine(machine) {
    if (CallWorkers::onWorker()) {
      machine.callWorkers().waitBegins();
    } else {
      if (!prompt)
        machine.cpu().watchProgram();

      machine.cpu().hostWait(true);
    }
  }

  ~HostWait() {
    if (CallWorkers::onWorker())
      machine.callWorkers().waitEnds();
    else
      machine.cpu().hostWait(false);
  }

  Machine &machine;
};

// 'n' bytes of the program at 'addr' for a host call that runs without the
// lock. Where the CPU runner can, data() points into the memory of the program,
// which stays mapped until the destructor even if another thread unmaps it.
// Elsewhere it is a copy, which the constructor fills unless 'write' says that
// the host call writes it.
class HostBuffer {
public:
  HostBuffer(Memory &memory, uint64_t addr, size_t n, bool write)
      : memory(memory), addr(addr), n(n), p(memory.pin(addr, n, write)) {
    if (!p) {
      copy = Bytes(n);
      ok = write || memory.read(addr, copy.mutableData(), n);
    }
  }

  ~HostBuffer() {
    if (p)
      memory.unpin(p, n);
  }

  HostBuffer(const HostBuffer &) = delete;

  // False: EFAULT, the program has no such memory. Do not make the call.
  bool valid() const { return ok; }

  uint8_t *data() { return p ? p : copy.mutableData(); }

  // After a call that has written the first K bytes of data(): puts them into
  // the memory of the program if data() is a copy. False: EFAULT.
  bool filled(size_t k) {
    return p || !k || memory.store(addr, copy.data(), k);
  }

private:
  Memory &memory;
  uint64_t addr;
  size_t n;
  uint8_t *p;
  Bytes copy;
  bool ok = true;
};

#endif // OSXCROSS_MACHO_RUN_CORE_HOST_WAIT_H
