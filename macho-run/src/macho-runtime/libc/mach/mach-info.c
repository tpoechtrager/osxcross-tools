/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The Mach calls that ask about the host, the task and a thread: host_info, host_statistics(64),
   host_processor_info, task_info and thread_info. The values come from mrun_sysinfo
   (src/loader/syscalls/system/system-info.cpp), see sysctl.c. The task is the loader process, which the guest
   program runs in: its memory is that of the loader, with the guest's address space inside. */
#include <mach/host_info.h>
#include <mach/machine.h>
#include <mach/processor_info.h>
#include <mach/task_info.h>
#include <mach/thread_info.h>
#include <mach/vm_statistics.h>
#include <string.h>
#include <unistd.h>

#include "mrun-sysinfo.h"

typedef unsigned int port_t;
typedef int kern_t;

#define KERN_OK 0
#define KERN_BAD_ARG 4
#define KERN_FAIL 5

extern int mrun_host_snapshot(struct mrun_sysinfo_host* h);
extern long mrun_sysinfo(long what, void* buf, unsigned long size, long arg);
extern int mrun_cpu_type(void);
extern int mrun_cpu_subtype(void);
extern int mrun_clock_ns(int id, unsigned long long* ns);
extern int getpagesize(void);
extern int getpid(void);
extern port_t mach_task_self_;
extern long mrun_vm_query(long what, unsigned long addr, unsigned long long* block);
extern unsigned mach_thread_self(void);
extern int mrun_thread_runs(unsigned id);
extern int vm_allocate(port_t task, unsigned long* addr, unsigned long size, int flags);

static unsigned pages(unsigned long long bytes) {
  unsigned long long p = bytes / (unsigned)getpagesize();

  return p > 0xffffffffull ? 0xffffffffu : (unsigned)p;
}

static int clamp32(unsigned long long v) {
  return v > 0x7fffffffull ? 0x7fffffff : (int)v;
}

/* A count too small is KERN_FAILURE, as on Darwin. */
#define NEED(count, n)       \
  do {                       \
    if (*(count) < (n))      \
      return KERN_FAIL;      \
  } while (0)

kern_t host_info(port_t host, int flavor, int* info, unsigned int* count) {
  struct mrun_sysinfo_host s;
  (void)host;
  mrun_host_snapshot(&s);

  if (flavor == HOST_BASIC_INFO) {
    host_basic_info_data_t* h = (host_basic_info_data_t*)info;

    NEED(count, HOST_BASIC_INFO_COUNT);
    memset(h, 0, sizeof(*h));
    h->max_cpus = h->avail_cpus = h->logical_cpu = h->logical_cpu_max = (int)s.ncpu;
    h->physical_cpu = h->physical_cpu_max = (int)s.physical;
    h->memory_size = (natural_t)clamp32(s.memsize); /* Darwin caps it at 2 GB */
    h->max_mem = s.memsize;
    /* The slice that runs: Apple's tools (otool, nm, size, lipo) choose the slice of a universal file by it. An Intel
       Mac reports CPU_TYPE_X86 with the subtype of x86_64h (checked on macOS 26). */
#if defined(__x86_64__)
    h->cpu_type = CPU_TYPE_X86;
    h->cpu_subtype = CPU_SUBTYPE_X86_64_H;
#else
    h->cpu_type = mrun_cpu_type();
    h->cpu_subtype = mrun_cpu_subtype();
#endif
    *count = HOST_BASIC_INFO_COUNT;
    return KERN_OK;
  }

  if (flavor == HOST_SCHED_INFO) {
    host_sched_info_data_t* h = (host_sched_info_data_t*)info;

    NEED(count, HOST_SCHED_INFO_COUNT);
    h->min_timeout = 10;
    h->min_quantum = 10;
    *count = HOST_SCHED_INFO_COUNT;
    return KERN_OK;
  }

  return KERN_BAD_ARG;
}

/* The ticks of all CPUs, 100 per second: user, system, idle, nice. */
static void cpu_load(host_cpu_load_info_data_t* c, const struct mrun_sysinfo_host* s) {
  struct mrun_cpu_ticks t[256];
  long n = mrun_sysinfo(MRUN_SYSINFO_CPU_TICKS, t, sizeof t, 0);
  unsigned long long u = 0, sy = 0, id = 0, ni = 0;

  (void)s;
  for (long i = 0; i < n; i++) {
    u += t[i].user;
    sy += t[i].system;
    id += t[i].idle;
    ni += t[i].nice;
  }

  c->cpu_ticks[CPU_STATE_USER] = (natural_t)u;
  c->cpu_ticks[CPU_STATE_SYSTEM] = (natural_t)sy;
  c->cpu_ticks[CPU_STATE_IDLE] = (natural_t)id;
  c->cpu_ticks[CPU_STATE_NICE] = (natural_t)ni;
}

static void fill_vm_stats(vm_statistics64_data_t* v, const struct mrun_sysinfo_host* s) {
  memset(v, 0, sizeof(*v));
  v->free_count = pages(s->mem_avail ? s->mem_avail : s->mem_free); /* free and reclaimable memory of the host */
  v->active_count = pages(s->mem_active);
  v->inactive_count = pages(s->mem_inactive);
  v->wire_count = pages(s->mem_wired);
  v->faults = s->faults;
  v->pageins = s->pageins;
  v->pageouts = s->pageouts;
#ifdef TASK_VM_INFO /* the SDKs before iOS 5 have neither these fields nor the flavors below */
  v->swapins = s->swapins;
  v->swapouts = s->swapouts;
#endif
}

static kern_t host_stats(int flavor, int* info, unsigned int* count, int wide) {
  struct mrun_sysinfo_host s;
  mrun_host_snapshot(&s);

  if (flavor == HOST_CPU_LOAD_INFO) {
    NEED(count, HOST_CPU_LOAD_INFO_COUNT);
    cpu_load((host_cpu_load_info_data_t*)info, &s);
    *count = HOST_CPU_LOAD_INFO_COUNT;
    return KERN_OK;
  }

  if (flavor == HOST_LOAD_INFO) {
    host_load_info_data_t* l = (host_load_info_data_t*)info;

    NEED(count, HOST_LOAD_INFO_COUNT);
    memset(l, 0, sizeof(*l));

    for (int i = 0; i < 3; i++)
      l->avenrun[i] = (integer_t)(s.load[i] * LOAD_SCALE / 1000);
    *count = HOST_LOAD_INFO_COUNT;
    return KERN_OK;
  }

  if (flavor == (wide ? HOST_VM_INFO64 : HOST_VM_INFO)) {
    vm_statistics64_data_t v;

    fill_vm_stats(&v, &s);

    if (wide) {
      NEED(count, HOST_VM_INFO64_COUNT);
      memcpy(info, &v, sizeof v);
      *count = HOST_VM_INFO64_COUNT;
    } else {
      vm_statistics_data_t* o = (vm_statistics_data_t*)info;

      NEED(count, HOST_VM_INFO_COUNT);
      memset(o, 0, sizeof *o);
      o->free_count = v.free_count;
      o->active_count = v.active_count;
      o->inactive_count = v.inactive_count;
      o->wire_count = v.wire_count;
      o->faults = (natural_t)v.faults;
      o->pageins = (natural_t)v.pageins;
      o->pageouts = (natural_t)v.pageouts;
      *count = HOST_VM_INFO_COUNT;
    }

    return KERN_OK;
  }

  return KERN_BAD_ARG;
}

kern_t host_statistics(port_t host, int flavor, int* info, unsigned int* count) {
  (void)host;
  return host_stats(flavor, info, count, 0);
}

kern_t host_statistics64(port_t host, int flavor, int* info, unsigned int* count) {
  (void)host;
  return host_stats(flavor, info, count, 1);
}

/* The array comes from vm_allocate, as from the kernel; the caller frees it with vm_deallocate. */
kern_t host_processor_info(port_t host, int flavor, unsigned int* cpu_count, int** info, unsigned int* info_count) {
  struct mrun_sysinfo_host s;
  struct mrun_cpu_ticks t[256];
  unsigned n, per, i;
  unsigned long addr = 0, size;
  (void)host;

  if (flavor != PROCESSOR_BASIC_INFO && flavor != PROCESSOR_CPU_LOAD_INFO)
    return KERN_BAD_ARG;

  mrun_host_snapshot(&s);
  n = (unsigned)s.ncpu;
  per = flavor == PROCESSOR_BASIC_INFO ? PROCESSOR_BASIC_INFO_COUNT : PROCESSOR_CPU_LOAD_INFO_COUNT;
  size = (unsigned long)n * per * sizeof(int);

  if (vm_allocate(mach_task_self_, &addr, size, 1 /* VM_FLAGS_ANYWHERE */) != KERN_OK)
    return KERN_FAIL;

  if (flavor == PROCESSOR_CPU_LOAD_INFO) {
    long got = mrun_sysinfo(MRUN_SYSINFO_CPU_TICKS, t, sizeof t, 0);
    processor_cpu_load_info_data_t* p = (processor_cpu_load_info_data_t*)addr;

    for (i = 0; i < n; i++) {
      int have = (long)i < got;

      p[i].cpu_ticks[CPU_STATE_USER] = have ? (unsigned)t[i].user : 0;
      p[i].cpu_ticks[CPU_STATE_SYSTEM] = have ? (unsigned)t[i].system : 0;
      p[i].cpu_ticks[CPU_STATE_IDLE] = have ? (unsigned)t[i].idle : 0;
      p[i].cpu_ticks[CPU_STATE_NICE] = have ? (unsigned)t[i].nice : 0;
    }
  } else {
    processor_basic_info_data_t* p = (processor_basic_info_data_t*)addr;

    for (i = 0; i < n; i++) {
      p[i].cpu_type = mrun_cpu_type();
      p[i].cpu_subtype = mrun_cpu_subtype();
      p[i].running = 1;
      p[i].slot_num = (int)i;
      p[i].is_master = i == 0;
    }
  }

  *cpu_count = n;
  *info = (int*)addr;
  *info_count = n * per;
  return KERN_OK;
}

static int is_task(port_t task) {
  return task == mach_task_self_;
}

static void time_value(time_value_t* t, unsigned long long us) {
  t->seconds = (integer_t)(us / 1000000);
  t->microseconds = (integer_t)(us % 1000000);
}

/* The lowest mapping and the end of the address space that the program can map: on a 64-bit host, the smaller
   of the host's limit (2^47 on x86_64, 2^39 on many aarch64 kernels) and Darwin's. */
static void mrun_vm_limits(unsigned long long* min, unsigned long long* max) {
  unsigned long long b[2] = {0, 0};

  mrun_vm_query(1, 0, b);
  *min = b[0];
  *max = b[1];
}

kern_t task_info(port_t task, int flavor, int* info, unsigned int* count) {
  struct mrun_proc_info p;

  if (!is_task(task))
    return KERN_BAD_ARG;

  if (mrun_sysinfo(MRUN_SYSINFO_SELF, &p, sizeof p, 0) < 0)
    return KERN_FAIL;

  switch (flavor) {
    case TASK_BASIC_INFO_32: {
      task_basic_info_32_data_t* b = (task_basic_info_32_data_t*)info;

      NEED(count, TASK_BASIC_INFO_32_COUNT);
      memset(b, 0, sizeof *b);
      b->virtual_size = (natural_t)(p.vsize > 0xffffffffull ? 0xffffffffull : p.vsize);
      b->resident_size = (natural_t)(p.rss > 0xffffffffull ? 0xffffffffull : p.rss);
      time_value(&b->user_time, p.user_us);
      time_value(&b->system_time, p.system_us);
      b->policy = POLICY_TIMESHARE;
      *count = TASK_BASIC_INFO_32_COUNT;
      return KERN_OK;
    }
    case TASK_BASIC_INFO_64: {
      task_basic_info_64_data_t* b = (task_basic_info_64_data_t*)info;

      NEED(count, sizeof *b / sizeof(natural_t));
      memset(b, 0, sizeof *b);
      b->virtual_size = p.vsize;
      b->resident_size = p.rss;
      time_value(&b->user_time, p.user_us);
      time_value(&b->system_time, p.system_us);
      b->policy = POLICY_TIMESHARE;
      *count = sizeof *b / sizeof(natural_t);
      return KERN_OK;
    }
#ifdef MACH_TASK_BASIC_INFO
    case MACH_TASK_BASIC_INFO: {
      mach_task_basic_info_data_t* b = (mach_task_basic_info_data_t*)info;

      NEED(count, MACH_TASK_BASIC_INFO_COUNT);
      memset(b, 0, sizeof *b);
      b->virtual_size = p.vsize;
      b->resident_size = b->resident_size_max = p.rss;
      time_value(&b->user_time, p.user_us);
      time_value(&b->system_time, p.system_us);
      b->policy = POLICY_TIMESHARE;
      *count = MACH_TASK_BASIC_INFO_COUNT;
      return KERN_OK;
    }
#endif
    case TASK_THREAD_TIMES_INFO: {
      task_thread_times_info_data_t* b = (task_thread_times_info_data_t*)info;

      NEED(count, TASK_THREAD_TIMES_INFO_COUNT);
      time_value(&b->user_time, p.user_us);
      time_value(&b->system_time, p.system_us);
      *count = TASK_THREAD_TIMES_INFO_COUNT;
      return KERN_OK;
    }
#ifdef TASK_VM_INFO
    case TASK_VM_INFO: {
      task_vm_info_data_t b;
      unsigned n = (unsigned)(sizeof b / sizeof(natural_t));
      unsigned long long min, max; /* mach_vm_address_t has 32 bits below iOS 5.0 */

      NEED(count, TASK_VM_INFO_REV0_COUNT);
      memset(&b, 0, sizeof b);
      b.virtual_size = p.vsize;
      b.page_size = getpagesize();
      b.resident_size = b.resident_size_peak = p.rss;
      b.internal = p.rss;
      b.phys_footprint = p.rss; /* no compressor or shared memory to subtract */
      mrun_vm_limits(&min, &max);
      b.min_address = min;
      b.max_address = max;
      n = *count < n ? *count : n;
      memcpy(info, &b, n * sizeof(natural_t));
      *count = n;
      return KERN_OK;
    }
#endif
  }

  return KERN_BAD_ARG;
}

/* THREAD_BASIC_INFO: the CPU time is known for the calling thread only; other threads show 0. THREAD_IDENTIFIER_INFO: the
   thread_id is that of pthread_threadid_np, by which LeakSanitizer finds the threads it suspended; the rest is 0. */
kern_t thread_info(port_t thread, int flavor, int* info, unsigned int* count) {
  thread_basic_info_data_t* b = (thread_basic_info_data_t*)info;
  unsigned long long ns = 0;

#ifdef THREAD_IDENTIFIER_INFO
  if (flavor == THREAD_IDENTIFIER_INFO) {
    thread_identifier_info_data_t id;

    if (!mrun_thread_runs(thread))
      return KERN_BAD_ARG;

    NEED(count, THREAD_IDENTIFIER_INFO_COUNT);
    memset(&id, 0, sizeof id);
    id.thread_id = (uint64_t)getpid() << 32 | thread; /* the port is the thread number */
    memcpy(info, &id, sizeof id);
    *count = THREAD_IDENTIFIER_INFO_COUNT;
    return KERN_OK;
  }
#endif

  if (flavor != THREAD_BASIC_INFO)
    return KERN_BAD_ARG;

  NEED(count, THREAD_BASIC_INFO_COUNT);
  memset(b, 0, sizeof *b);

  if (thread == mach_thread_self() && mrun_clock_ns(16, &ns) != 0)
    ns = 0;

  time_value(&b->user_time, ns / 1000);
  b->policy = POLICY_TIMESHARE;
  b->run_state = TH_STATE_RUNNING;
  *count = THREAD_BASIC_INFO_COUNT;
  return KERN_OK;
}
