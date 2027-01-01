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

// Process ids, resource limits and the CPU times.
#include "core/options.h"
#include "core/machine.h"
#include "guest/address-space.h"
#include "guest/darwin-errors.h"
#include "support/own-descriptors.h"
#include "support/process-times.h"
#include "syscalls/process/children.h"
#include "syscalls/process/process-calls.h"
#include <algorithm>
#include <algorithm>
#include <cerrno>
#include <climits>
#include <sys/resource.h>
#include <unistd.h>

// struct rusage as 18 int64 values: user and system time (seconds,
// microseconds), then the 14 counters. ru_maxrss is in bytes on Darwin and in
// KiB on Linux.
void ProcessCalls::writeUsage(uint64_t addr, const struct rusage &ru) {
  int64_t v[18] = {(int64_t)ru.ru_utime.tv_sec,
                   (int64_t)ru.ru_utime.tv_usec,
                   (int64_t)ru.ru_stime.tv_sec,
                   (int64_t)ru.ru_stime.tv_usec,
#ifdef __APPLE__
                   (int64_t)ru.ru_maxrss,
#else
                   (int64_t)ru.ru_maxrss * 1024,
#endif
                   ru.ru_ixrss,
                   ru.ru_idrss,
                   ru.ru_isrss,
                   ru.ru_minflt,
                   ru.ru_majflt,
                   ru.ru_nswap,
                   ru.ru_inblock,
                   ru.ru_oublock,
                   ru.ru_msgsnd,
                   ru.ru_msgrcv,
                   ru.ru_nsignals,
                   ru.ru_nvcsw,
                   ru.ru_nivcsw};
  machine.mem().mustWrite(addr, v, sizeof(v));
}

// Darwin's resource numbers: CPU 0, FSIZE 1, DATA 2, STACK 3, CORE 4, AS 5,
// MEMLOCK 6, NPROC 7, NOFILE 8.
static int hostResource(uint64_t r) {
#ifndef RLIMIT_AS // OpenBSD; Darwin's RLIMIT_AS is its RLIMIT_RSS
  const int RLIMIT_AS = RLIMIT_RSS;
#endif
  static const int Map[] = {RLIMIT_CPU,     RLIMIT_FSIZE, RLIMIT_DATA,
                            RLIMIT_STACK,   RLIMIT_CORE,  RLIMIT_AS,
                            RLIMIT_MEMLOCK, RLIMIT_NPROC, RLIMIT_NOFILE};
  return r < sizeof(Map) / sizeof(Map[0]) ? Map[r] : -1;
}

static const uint64_t DarwinRlimInfinity = (1ull << 63) - 1;
// The hard limit of descriptors that the program set; fdBase() caps it.
static uint64_t programHardFds = DarwinRlimInfinity;

// The result of a host call that fails with a negative value and errno.
static int64_t hostResult(long v) { return v < 0 ? -processError(errno) : v; }

int64_t ProcessCalls::getGroups(int n, uint64_t addr) {
  if (n < 0)
    return -EINVAL;

  // no process is in more groups than this
  n = std::min(n, NGROUPS_MAX + 1);
  std::vector<gid_t> g(n ? n : 1);
  int got = getgroups(n, g.data());

  if (got > 0 && n) {
    std::vector<uint32_t> out(g.begin(), g.begin() + got);
    machine.mem().mustWrite(addr, out.data(), got * 4);
  }

  return hostResult(got);
}

int64_t ProcessCalls::getLimit(uint32_t resource, uint64_t addr) {
  const int res = hostResource(resource);
  uint64_t v[2];
  struct rlimit rl;

  if (res < 0)
    return -EINVAL;

  if (getrlimit(res, &rl) != 0)
    return hostResult(-1);

  v[0] = rl.rlim_cur == RLIM_INFINITY || rl.rlim_cur > DarwinRlimInfinity
             ? DarwinRlimInfinity
             : rl.rlim_cur;
  v[1] = rl.rlim_max == RLIM_INFINITY || rl.rlim_max > DarwinRlimInfinity
             ? DarwinRlimInfinity
             : rl.rlim_max;

  if (res == RLIMIT_NOFILE) // the descriptors above are the loader's
    v[1] = std::min({v[1], programHardFds, (uint64_t)fdBase()});

  // the stack of the main thread is --stack-mb, whatever the host allows
  if (res == RLIMIT_STACK)
    v[0] = v[1] = stackSize;

  machine.mem().mustWrite(addr, v, 16);
  return 0;
}

int64_t ProcessCalls::setLimit(uint32_t resource, uint64_t addr) {
  const int res = hostResource(resource);
  uint64_t v[2];
  struct rlimit rl;

  if (res < 0)
    return -EINVAL;

  machine.mem().mustRead(addr, v, 16);

  if (v[0] > v[1])
    return -EINVAL;

  if (res == RLIMIT_STACK) // cannot change the stack of the running program
    return v[0] == stackSize && v[1] == stackSize ? 0 : -EPERM;

  if (res == RLIMIT_NOFILE) {
    // The host keeps its hard limit, which the loader needs.
    struct rlimit host;

    if (v[1] > (uint64_t)fdBase())
      return -EPERM;

    if (getrlimit(res, &host) != 0)
      return hostResult(-1);

    host.rlim_cur = v[0];
    programHardFds = v[1];
    return hostResult(setrlimit(res, &host));
  }

  rl.rlim_cur = v[0] >= DarwinRlimInfinity ? RLIM_INFINITY : v[0];
  rl.rlim_max = v[1] >= DarwinRlimInfinity ? RLIM_INFINITY : v[1];
  return hostResult(setrlimit(res, &rl));
}

int64_t ProcessCalls::resourceUsage(int who, uint64_t addr) {
  struct rusage ru;

  if (who != RUSAGE_SELF && who != RUSAGE_CHILDREN)
    return -EINVAL;

  if (getrusage(who, &ru) != 0)
    return hostResult(-1);

  // With --native the program runs in the helper: add its times to those of
  // the loader, which works for it.
  if (who == RUSAGE_SELF && machine.cpu().hostPid() > 0) {
    uint64_t user = 0, system = 0;
    addProcessTimes(machine.cpu().hostPid(), user, system);
    addTime(ru.ru_utime, user);
    addTime(ru.ru_stime, system);
  } else if (who == RUSAGE_CHILDREN) {
    addTime(ru.ru_utime, children.reapedUserUs());
    addTime(ru.ru_stime, children.reapedSystemUs());
  }

  writeUsage(addr, ru);
  return 0;
}

// Process ids and resource limits. The result is the value or a negative errno.
int64_t ProcessCalls::processInfo(uint64_t op, uint64_t a, uint64_t b) {
  // Integer arguments are 32 bits; arm64_32 leaves the upper half of the
  // register undefined.
  const int ia = (int32_t)a, ib = (int32_t)b;

  switch (op) {
  case 0: // getuid()
    return getuid();

  case 1: // geteuid()
    return geteuid();

  case 2: // getgid()
    return getgid();

  case 3: // getegid()
    return getegid();

  case 4: // getgroups(a, b)
    return getGroups(ia, b);

  case 5: // getpgid(pid)
    return hostResult(getpgid(ia));

  case 6: // setpgid(pid, pgrp)
    if (int r = setpgid(ia, ib))
      return hostResult(r);

    if (ia == 0 || ia == getpid())
      machine.cpu().setGroup(getpgrp());

    return 0;

  case 7: // getsid(pid)
    return hostResult(getsid(ia));

  case 8: { // setsid()
    const pid_t sid = setsid();

    if (sid > 0)
      machine.cpu().setGroup(0);

    return hostResult(sid);
  }

  case 9: // getrlimit(a, uint64_t b[2])
    return getLimit((uint32_t)a, b);

  case 10: // setrlimit
    return setLimit((uint32_t)a, b);

  case 11: // getrusage(a, b): RUSAGE_SELF 0, RUSAGE_CHILDREN -1 as on Linux
    return resourceUsage(ia, b);
  }

  return -EINVAL;
}

// The size of the arguments and the environment of the program, which go to
// 'buf' if 'size' is large enough (mrun-extras.h).
int64_t ProcessCalls::programArguments(uint64_t buf, uint64_t size) {
  const Options &o = machine.options();
  char real[4096];
  std::string exe = realpath(o.program.c_str(), real) ? real : o.program;
  std::string data;
  int32_t argc = (int32_t)o.args.size() + 1;

  data.append((const char *)&argc, 4);
  data += exe;
  data.push_back(0);
  data += o.argv0.empty() ? o.program : o.argv0;
  data.push_back(0);

  for (const std::string &arg : o.args) {
    data += arg;
    data.push_back(0);
  }

  for (const std::string &var : o.env) {
    if (var.find('=') != std::string::npos) {
      data += var;
      data.push_back(0);
    }
  }

  if (buf && data.size() <= size &&
      !machine.mem().store(buf, data.data(), data.size()))
    return -darwin::BAD_ADDRESS;

  return (int64_t)data.size();
}
