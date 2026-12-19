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

#ifndef OSXCROSS_COMMON_BASE_UTIL_THREAD_BUDGET_H
#define OSXCROSS_COMMON_BASE_UTIL_THREAD_BUDGET_H

// The number of threads that may work at the same time. Several groups of
// threads (for example the decoders and the encoders of a pipeline) can each
// have threads of their own, so that one group can use all the slots while
// the other has nothing to do. A thread works only while it holds a slot,
// which bounds the busy threads in total. Waiting threads get the slots in
// the order in which they asked.

#include <cstdint>

#include "common/base/platform/platform.h"

namespace util {

class ThreadBudget {
public:
  // 'slots' is the number of slots; 0 means 1.
  explicit ThreadBudget(unsigned slots);

  ThreadBudget(const ThreadBudget &) = delete;
  ThreadBudget &operator=(const ThreadBudget &) = delete;

  unsigned slots() const { return total; }

  // Blocks until a slot is free and all threads that asked before have got
  // theirs. A blocked acquire() cannot be cancelled.
  void acquire();

  // Gives a slot back. Only a thread that holds one calls it.
  void release();

private:
  platform::Mutex mutex;
  platform::Condition changed;
  unsigned total;
  unsigned free;
  uint64_t nextTicket;
  uint64_t serving;
};

// Holds a slot for the lifetime of the object. Without a budget (a null
// pointer) it holds nothing. The budget must outlive the object.
class BudgetSlot {
public:
  explicit BudgetSlot(ThreadBudget *budget) : budget(budget) {
    if (budget)
      budget->acquire();
  }

  ~BudgetSlot() {
    if (budget)
      budget->release();
  }

  BudgetSlot(const BudgetSlot &) = delete;
  BudgetSlot &operator=(const BudgetSlot &) = delete;

private:
  ThreadBudget *budget;
};

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_THREAD_BUDGET_H
