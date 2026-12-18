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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_EXTRACT_THREAD_BUDGET_H
#define XC_SDK_GEN_EXTRACT_THREAD_BUDGET_H

// The number of threads that may work at the same time. The decoders of the
// chunks and the encoders of the xz blocks each have threads of their own
// (so that one kind can use all the slots while the other has nothing to
// do), but a thread works only while it holds a slot, which makes -j N the
// bound of the busy threads in total. Waiting threads get the slots in the
// order in which they asked.

#include <cstdint>

#include "common/platform/platform.h"

namespace extract {

class ThreadBudget {
public:
  // At least 1 slot.
  explicit ThreadBudget(unsigned slots);

  ThreadBudget(const ThreadBudget &) = delete;
  ThreadBudget &operator=(const ThreadBudget &) = delete;

  unsigned slots() const { return total; }

  // Blocks until a slot is free and all threads that asked before have got
  // theirs.
  void acquire();
  void release();

private:
  platform::Mutex mutex;
  platform::Condition changed;
  unsigned total;
  unsigned free;
  uint64_t nextTicket;
  uint64_t serving;
};

// Holds a slot for the lifetime of the object.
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

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_THREAD_BUDGET_H
