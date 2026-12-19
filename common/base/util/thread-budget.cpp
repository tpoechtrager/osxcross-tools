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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/base/util/thread-budget.h"

namespace util {

ThreadBudget::ThreadBudget(unsigned slots)
    : total(slots ? slots : 1), free(total), nextTicket(0), serving(0) {}

void ThreadBudget::acquire() {
  platform::MutexLock lock(mutex);
  const uint64_t ticket = nextTicket++;

  while (ticket != serving || free == 0)
    changed.wait(mutex);

  free--;
  serving++;
  changed.notifyAll();
}

void ThreadBudget::release() {
  platform::MutexLock lock(mutex);
  free++;
  changed.notifyAll();
}

} // namespace util
