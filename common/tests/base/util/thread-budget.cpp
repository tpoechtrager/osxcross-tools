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

// ThreadBudget and BudgetSlot (base/util/thread-budget.h).

#include <atomic>

#include "common/base/platform/platform.h"
#include "common/base/util/thread-budget.h"
#include "test-framework/test.h"

TEST("a budget has at least one slot") {
  util::ThreadBudget none(0);
  CHECK_EQ(none.slots(), 1u);
  util::ThreadBudget three(3);
  CHECK_EQ(three.slots(), 3u);
}

TEST("a slot is free again after release") {
  util::ThreadBudget budget(1);
  budget.acquire();
  budget.release();
  budget.acquire();
  budget.release();

  {
    util::BudgetSlot slot(&budget);
  }

  // Without a budget a slot holds nothing.
  util::BudgetSlot none(nullptr);
  util::BudgetSlot again(&budget);
}

TEST("acquire blocks while all slots are held") {
  util::ThreadBudget budget(2);
  budget.acquire();
  budget.acquire();

  std::atomic<bool> got(false);
  platform::Thread thread;
  REQUIRE(thread.start([&] {
    budget.acquire();
    got = true;
    budget.release();
  }));

  // Both slots are held, so the thread cannot have one. A correct budget
  // never fails this check; it can only miss a bug.
  platform::sleepMilliseconds(100);
  CHECK(!got.load());

  budget.release();
  thread.join();
  CHECK(got.load());
  budget.release();
}
