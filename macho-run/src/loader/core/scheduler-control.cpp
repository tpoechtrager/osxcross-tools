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

// The registers of a thread: its first state, thread_suspend and the like, and
// what the debugger asks about threads. See core/scheduler.h.
#include "core/machine.h"
#include "core/scheduler.h"
#include "guest/darwin-errors.h"
#include <algorithm>

// Set the registers of a thread that has not run yet: the initial state, so all
// other registers are cleared.
void Scheduler::startThread(Thread *th) {
  Cpu &c = m.cpu();
  const ArchInfo &ai = m.arch();
  c.contextRestore(initial);
  uint64_t top = (th->stack + th->size) & ~15ull;

  // i386 (cdecl): a zero return address, then the arguments; esp + 4 is 16 byte
  // aligned, as after a call.
  if (ai.kind == ARCH_I386) {
    uint32_t frame[4] = {0, (uint32_t)th->fn, (uint32_t)th->arg, 0};
    m.mem().mustWrite(top - 20, frame, sizeof frame);
    c.setReg(Reg::SP, top - 20);
    c.setReg(Reg::PC, th->entry);
    return;
  }

  c.setReg(Reg::ARG0, th->fn);
  c.setReg(Reg::ARG1, th->arg);

  if (ai.x86) {
    // as after a call: the (zero) return address is at [rsp]
    m.mem().writeWord(top - 8, 0, 8);
    c.setReg(Reg::SP, top - 8);
    c.setReg(Reg::PC, th->entry);
    return;
  }

  c.setReg(Reg::SP, top);
  if (!ai.a64)
    c.setReg(Reg::LR, 0);

  // ARM32: bit 0 of the entry (Thumb) goes to the CPSR through setReg
  c.setReg(Reg::PC, m.mem().stripPointer(th->entry));
}

Scheduler::Thread *Scheduler::findThread(uint64_t id) {
  Thread *th = nullptr;

  for (auto &t : order)
    if (t->id == id && t->state != DONE)
      th = t.get();

  return th;
}

void Scheduler::returnState(const std::vector<uint64_t> &v, uint64_t buf,
                            uint64_t size) {
  const int width = m.arch().a64 ? 8 : m.arch().ws;
  const size_t n = std::min<size_t>(v.size(), (size_t)size);

  for (size_t i = 0; i < n; i++)
    m.mem().writeWord(buf + i * width, v[i], width);

  m.setRet(n);
}

// The program sees lr without a signature, which stays unless the program
// changes lr.
void Scheduler::accessState(std::vector<uint64_t> &v, bool put) {
  Cpu &c = m.cpu();
  std::vector<uint64_t> now = c.threadState();

  if (put) {
    if (m.arch().a64 && v.size() > LR)
      v[LR] = keepSignature(m.mem(), now[LR], v[LR]);

    c.setThreadState(v);
  } else {
    v = now;

    if (m.arch().a64)
      v[LR] = m.mem().stripPointer(v[LR]);
  }
}

bool Scheduler::finishWait(Thread *th) {
  if (th->state != READY || !th->hasRet)
    return false;

  m.setRet(th->ret);
  th->hasRet = false;
  return true;
}

void Scheduler::accessSavedState(Thread *th, std::vector<uint64_t> &v,
                                 bool put) {
  Cpu &c = m.cpu();

  // Load the context of the thread, read or change it, and put the running
  // thread's back.
  Cpu::Context mine = c.contextSave();

  if (th->ctx)
    c.contextRestore(th->ctx);
  else
    startThread(th);

  const bool finished = finishWait(th);
  accessState(v, put);

  // the worker sets the result when the thread runs again
  if (put && th->state == IN_HOST && m.callWorkers().answered(th->worker))
    th->written = v;

  if (put || finished) {
    Cpu::Context fresh = c.contextSave();

    if (th->ctx)
      c.contextFree(th->ctx);

    th->ctx = fresh;
  }

  c.contextRestore(mine);
  c.contextFree(mine);
}

void Scheduler::controlHostThread(uint64_t op, uint64_t id,
                                  std::vector<uint64_t> &v, uint64_t buf,
                                  uint64_t size) {
  Cpu &c = m.cpu();
  int k = op == 0   ? c.suspendThread(id)
          : op == 1 ? c.resumeThread(id)
          : op <= 3 ? c.accessThread(id, v, op == 3)
                    : darwin::MACH_INVALID_ARGUMENT;

  if (op != 2)
    m.setRet(k);
  else if (k != darwin::MACH_SUCCESS)
    m.setRet(-(int64_t)k);
  else
    returnState(v, buf, size);
}

// thread_suspend, thread_resume, thread_get_state (it returns the number of
// registers or the negative Mach kernel result) and thread_set_state. With real
// threads the CPU does it. Otherwise another thread has a saved context (or has
// not started); its registers are read and written by loading the context into
// the CPU for a moment.
void Scheduler::control(uint64_t op, uint64_t id, uint64_t buf, uint64_t size) {
  Cpu &c = m.cpu();
  const int width = m.arch().a64 ? 8 : m.arch().ws; // of a register in BUF
  std::vector<uint64_t> v;

  if (op == 3) {
    if (size > 64) {
      m.setRet(darwin::MACH_INVALID_ARGUMENT);
      return;
    }

    for (uint64_t i = 0; i < size; i++)
      v.push_back(m.mem().readWord(buf + i * width, width));
  }

  if (c.realThreads()) {
    controlHostThread(op, id, v, buf, size);
    return;
  }

  Thread *th = findThread(id);

  if (!th) {
    m.setRet(op == 2 ? -(int64_t)darwin::MACH_INVALID_ARGUMENT
                     : darwin::MACH_INVALID_ARGUMENT);
    return;
  }

  switch (op) {
  case 0: // thread_suspend
    th->suspended++;
    m.setRet(darwin::MACH_SUCCESS);

    if (th == cur) { // it stops until another thread resumes it
      switchAsked = true;
      c.stop();
    }

    return;

  case 1: // thread_resume
    if (!th->suspended) {
      m.setRet(darwin::MACH_FAILURE);
      return;
    }

    th->suspended--;
    m.setRet(darwin::MACH_SUCCESS);
    return;

  case 2:
  case 3: {
    const bool put = op == 3;

    if (th == cur)
      accessState(v, put);
    else
      accessSavedState(th, v, put);

    if (!put) {
      returnState(v, buf, size);
      return;
    }

    m.setRet(darwin::MACH_SUCCESS);
    return;
  }

  default:
    m.setRet(darwin::MACH_INVALID_ARGUMENT);
    return;
  }
}

std::vector<uint64_t> Scheduler::threadIds() const {
  std::vector<uint64_t> v;

  for (auto &t : order)
    if (t->state != DONE)
      v.push_back(t->id);

  if (v.empty())
    v.push_back(1);

  return v;
}

bool Scheduler::withThread(uint64_t id, const std::function<void()> &fn) {
  if (!cur || cur->id == id) {
    fn();
    return true;
  }

  Thread *th = findThread(id);

  if (!th)
    return false;

  Cpu &c = m.cpu();
  Cpu::Context mine = c.contextSave();

  if (th->ctx) {
    c.contextRestore(th->ctx);
    c.contextFree(th->ctx);
  } else {
    startThread(th);
  }

  finishWait(th);
  fn();
  th->ctx = c.contextSave();
  c.contextRestore(mine);
  c.contextFree(mine);
  return true;
}

bool Scheduler::selectThread(uint64_t id) {
  if (!cur || cur->id == id)
    return true;

  for (auto &t : order) {
    if (t->id == id && t->state == READY) {
      switchTo(t.get());
      return true;
    }
  }

  return false;
}
