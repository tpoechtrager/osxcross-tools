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

// A host call that can block runs with the lock of the loader state released
// (real threads), or while other green threads run (CallWorkers). PROMPT: it
// may take long, but waits for no other process.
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

// The N bytes of the program at ADDR for a host call that runs unlocked.
// WRITE: the call fills them.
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

  // False: EFAULT, the program has no such memory.
  bool valid() const { return ok; }

  uint8_t *data() { return p ? p : copy.mutableData(); }

  // The call has written the first K bytes. False: EFAULT.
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
