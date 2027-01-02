/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The answer of the loader call mrun_sysinfo (src/loader/syscalls/system/system-info.cpp), shared by the loader
   and the C library. Every member has the same size and offset for all guest architectures. */
#pragma once
#include <stdint.h>

/* The macOS release that macOS programs see without MACHO_RUN_OS_VERSION, and its build. */
#define MRUN_MACOS_VERSION 260000
#define MRUN_MACOS_BUILD "25A5279m"

/* The major version of Darwin that belongs to the macOS VERSION (major * 10000 + minor * 100 + patch): 10.x is
   Darwin x + 4, 11 is 20 and so on, and from 26 on it is the number of macOS minus one. */
static inline unsigned mrun_darwin_major_of_macos(unsigned version) {
  unsigned major = version / 10000, minor = version / 100 % 100;

  return major >= 26 ? major - 1 : major == 10 ? minor + 4 : major + 9;
}

/* mrun_sysinfo(what, buffer, size, arg): the number of bytes written, or -1 when WHAT is unknown or the buffer is
   too small. */
enum {
  MRUN_SYSINFO_HOST = 0,      /* struct mrun_sysinfo_host */
  MRUN_SYSINFO_CPU_TICKS = 1, /* ncpu times struct mrun_cpu_ticks */
  MRUN_SYSINFO_SELF = 2,      /* struct mrun_proc_info of the loader process (the guest runs in it) */
  MRUN_SYSINFO_PROC = 3,      /* struct mrun_proc_info of the host process ARG; -1 when it does not exist */
  MRUN_SYSINFO_OS_VERSION = 4 /* uint64_t: the macOS version of MACHO_RUN_OS_VERSION as major * 10000 + minor * 100 + patch,
                                0 when it is not set */
};

#define MRUN_MAX_PERFLEVELS 4

struct mrun_perflevel {
  uint64_t logical, physical; /* CPUs and cores of the level */
  char name[16];
};

struct mrun_sysinfo_host {
  uint64_t size;                   /* of this structure */
  uint64_t ncpu;                   /* the CPUs that the program may use */
  uint64_t host_ncpu;              /* the CPUs that the host has online */
  uint64_t physical;               /* cores among the CPUs of ncpu */
  uint64_t memsize;                /* bytes of RAM */
  uint64_t mem_free, mem_avail, mem_active, mem_inactive, mem_wired; /* bytes */
  uint64_t swap_total, swap_used;  /* bytes */
  uint64_t load[3];                /* load average times 1000 */
  uint64_t boot_sec, boot_usec;
  uint64_t cpu_freq;               /* Hz of the fastest CPU, 0 when unknown */
  uint64_t cacheline, l1i, l1d, l2, l3; /* bytes, 0 when unknown */
  uint64_t hwcap, hwcap2;          /* Linux AT_HWCAP and AT_HWCAP2 of AArch64 (see below) */
  uint64_t max_proc, max_files;
  uint64_t faults, pageins, pageouts, swapins, swapouts; /* counters of the host */
  uint64_t nperflevels;
  struct mrun_perflevel perf[MRUN_MAX_PERFLEVELS];
  char hostname[64];
  char cpu_brand[64];
};

struct mrun_cpu_ticks {
  uint64_t user, nice, system, idle;
};

struct mrun_proc_info {
  uint64_t rss, vsize;       /* bytes */
  uint64_t user_us, system_us;
  uint64_t threads;
  uint64_t minor_faults, major_faults;
  uint64_t ctx_switches;
  uint64_t ppid, uid, gid;
  uint64_t start_sec;        /* start time, seconds since the epoch */
  uint64_t nice;             /* the value of the host plus 0x100 (unsigned) */
  uint64_t state;            /* the letter of /proc/<pid>/stat */
  char comm[32];
};
