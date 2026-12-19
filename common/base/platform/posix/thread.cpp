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

// Threads, mutexes and condition variables with pthreads (POSIX).

#include "common/base/platform/platform.h"

#include <cerrno>
#include <cstdlib>

#include <pthread.h>
#include <time.h>
#include <unistd.h>

namespace platform {

namespace {

// A failure of one of these calls leaves the program in a state that it
// cannot repair (an invalid or destroyed mutex), so it ends.
void check(int result) {
  if (result)
    abort();
}

struct ThreadState {
  std::function<void()> function;
  pthread_t thread;
};

void *runThread(void *argument) {
  static_cast<ThreadState *>(argument)->function();
  return nullptr;
}

} // unnamed namespace

unsigned getCpuCount() {
  const long count = sysconf(_SC_NPROCESSORS_ONLN);
  return count > 0 ? static_cast<unsigned>(count) : 1;
}

void sleepMilliseconds(unsigned milliseconds) {
  struct timespec time;
  time.tv_sec = static_cast<time_t>(milliseconds / 1000);
  time.tv_nsec = static_cast<long>(milliseconds % 1000) * 1000000L;

  while (nanosleep(&time, &time) && errno == EINTR) {
  }
}

Mutex::Mutex() : impl(new pthread_mutex_t) {
  check(pthread_mutex_init(static_cast<pthread_mutex_t *>(impl), nullptr));
}

Mutex::~Mutex() {
  pthread_mutex_destroy(static_cast<pthread_mutex_t *>(impl));
  delete static_cast<pthread_mutex_t *>(impl);
}

void Mutex::lock() {
  check(pthread_mutex_lock(static_cast<pthread_mutex_t *>(impl)));
}

void Mutex::unlock() {
  check(pthread_mutex_unlock(static_cast<pthread_mutex_t *>(impl)));
}

Condition::Condition() : impl(new pthread_cond_t) {
  check(pthread_cond_init(static_cast<pthread_cond_t *>(impl), nullptr));
}

Condition::~Condition() {
  pthread_cond_destroy(static_cast<pthread_cond_t *>(impl));
  delete static_cast<pthread_cond_t *>(impl);
}

void Condition::wait(Mutex &mutex) {
  check(pthread_cond_wait(static_cast<pthread_cond_t *>(impl),
                          static_cast<pthread_mutex_t *>(mutex.impl)));
}

void Condition::notifyOne() {
  check(pthread_cond_signal(static_cast<pthread_cond_t *>(impl)));
}

void Condition::notifyAll() {
  check(pthread_cond_broadcast(static_cast<pthread_cond_t *>(impl)));
}

Thread::Thread() : impl(nullptr) {}

Thread::~Thread() { join(); }

bool Thread::start(const std::function<void()> &function) {
  join();
  ThreadState *state = new ThreadState;
  state->function = function;
  const int error = pthread_create(&state->thread, nullptr, runThread, state);

  if (error) {
    delete state;
    errno = error;
    return false;
  }

  impl = state;
  return true;
}

void Thread::join() {
  ThreadState *state = static_cast<ThreadState *>(impl);

  if (!state)
    return;

  pthread_join(state->thread, nullptr);
  delete state;
  impl = nullptr;
}

} // namespace platform
