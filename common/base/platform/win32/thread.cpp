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

// Threads, mutexes and condition variables with the Windows API (Windows).

#include "common/base/platform/platform.h"
#include "common/base/platform/win32/native.h"

#include <cerrno>
#include <cstdlib>

namespace platform {

namespace {

struct ThreadState {
  std::function<void()> function;
  HANDLE thread;
};

DWORD WINAPI runThread(LPVOID argument) {
  static_cast<ThreadState *>(argument)->function();
  return 0;
}

} // unnamed namespace

unsigned getCpuCount() {
  const DWORD count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
  return count > 0 ? static_cast<unsigned>(count) : 1;
}

void sleepMilliseconds(unsigned milliseconds) { Sleep(milliseconds); }

// SRWLOCK and CONDITION_VARIABLE need no initialization or cleanup besides
// the initializer; they are allocated so that the header does not need the
// Windows types.
Mutex::Mutex() : impl(new SRWLOCK) {
  InitializeSRWLock(static_cast<SRWLOCK *>(impl));
}

Mutex::~Mutex() { delete static_cast<SRWLOCK *>(impl); }

void Mutex::lock() { AcquireSRWLockExclusive(static_cast<SRWLOCK *>(impl)); }

void Mutex::unlock() { ReleaseSRWLockExclusive(static_cast<SRWLOCK *>(impl)); }

Condition::Condition() : impl(new CONDITION_VARIABLE) {
  InitializeConditionVariable(static_cast<CONDITION_VARIABLE *>(impl));
}

Condition::~Condition() { delete static_cast<CONDITION_VARIABLE *>(impl); }

void Condition::wait(Mutex &mutex) {
  if (!SleepConditionVariableSRW(static_cast<CONDITION_VARIABLE *>(impl),
                                 static_cast<SRWLOCK *>(mutex.impl), INFINITE,
                                 0))
    abort();
}

void Condition::notifyOne() {
  WakeConditionVariable(static_cast<CONDITION_VARIABLE *>(impl));
}

void Condition::notifyAll() {
  WakeAllConditionVariable(static_cast<CONDITION_VARIABLE *>(impl));
}

Thread::Thread() : impl(nullptr) {}

Thread::~Thread() { join(); }

bool Thread::start(const std::function<void()> &function) {
  join();
  ThreadState *state = new ThreadState;
  state->function = function;
  state->thread = CreateThread(nullptr, 0, runThread, state, 0, nullptr);

  if (!state->thread) {
    const DWORD error = GetLastError();
    delete state;
    return win32::fail(error);
  }

  impl = state;
  return true;
}

void Thread::join() {
  ThreadState *state = static_cast<ThreadState *>(impl);

  if (!state)
    return;

  WaitForSingleObject(state->thread, INFINITE);
  CloseHandle(state->thread);
  delete state;
  impl = nullptr;
}

} // namespace platform
