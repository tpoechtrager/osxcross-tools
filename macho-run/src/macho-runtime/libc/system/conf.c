/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* sysconf, pathconf, fpathconf and confstr with the values of macOS. The limits that depend on the system (open
   files, memory, CPUs) come from the loader. */
#include <errno.h>
#include <stddef.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

extern int mrun_cpu_count(void);

long sysconf(int name) {
  struct rlimit rl;

  switch (name) {
    case _SC_ARG_MAX:
      return 1048576;
    case _SC_CHILD_MAX:
      return 2784;
    case _SC_OPEN_MAX:
      return getrlimit(RLIMIT_NOFILE, &rl) ? -1 : (long)(rl.rlim_cur > 0x7fffffff ? 0x7fffffff : rl.rlim_cur);
    case _SC_PAGESIZE:
      return getpagesize();
    case _SC_NPROCESSORS_CONF:
    case _SC_NPROCESSORS_ONLN:
      return mrun_cpu_count();
#ifdef _SC_PHYS_PAGES
    case _SC_PHYS_PAGES: /* the host's memory is not known to the guest: 4 GiB */
      return (long)(0x100000000ULL / (unsigned long)getpagesize());
#endif
#ifdef _SC_CLK_TCK
    case _SC_CLK_TCK:
      return 100;
#endif
#ifdef _SC_NGROUPS_MAX
    case _SC_NGROUPS_MAX:
      return 16;
#endif
#ifdef _SC_JOB_CONTROL
    case _SC_JOB_CONTROL:
      return 200112;
#endif
#ifdef _SC_SAVED_IDS
    case _SC_SAVED_IDS:
      return 1;
#endif
#ifdef _SC_VERSION
    case _SC_VERSION:
      return 200112;
#endif
#ifdef _SC_BC_BASE_MAX
    case _SC_BC_BASE_MAX:
      return 99;
#endif
#ifdef _SC_BC_DIM_MAX
    case _SC_BC_DIM_MAX:
      return 2048;
#endif
#ifdef _SC_BC_SCALE_MAX
    case _SC_BC_SCALE_MAX:
      return 99;
#endif
#ifdef _SC_BC_STRING_MAX
    case _SC_BC_STRING_MAX:
      return 1000;
#endif
#ifdef _SC_COLL_WEIGHTS_MAX
    case _SC_COLL_WEIGHTS_MAX:
      return 2;
#endif
#ifdef _SC_EXPR_NEST_MAX
    case _SC_EXPR_NEST_MAX:
      return 32;
#endif
#ifdef _SC_LINE_MAX
    case _SC_LINE_MAX:
      return 2048;
#endif
#ifdef _SC_RE_DUP_MAX
    case _SC_RE_DUP_MAX:
      return 255;
#endif
#ifdef _SC_2_VERSION
    case _SC_2_VERSION:
      return 200112;
#endif
#ifdef _SC_2_C_BIND
    case _SC_2_C_BIND:
      return 200112;
#endif
#ifdef _SC_2_C_DEV
    case _SC_2_C_DEV:
      return 200112;
#endif
#ifdef _SC_2_CHAR_TERM
    case _SC_2_CHAR_TERM:
      return 200112;
#endif
#ifdef _SC_2_FORT_DEV
    case _SC_2_FORT_DEV:
      return -1;
#endif
#ifdef _SC_2_FORT_RUN
    case _SC_2_FORT_RUN:
      return 200112;
#endif
#ifdef _SC_2_LOCALEDEF
    case _SC_2_LOCALEDEF:
      return 200112;
#endif
#ifdef _SC_2_SW_DEV
    case _SC_2_SW_DEV:
      return 200112;
#endif
#ifdef _SC_2_UPE
    case _SC_2_UPE:
      return 200112;
#endif
#ifdef _SC_STREAM_MAX
    case _SC_STREAM_MAX:
      return 256;
#endif
#ifdef _SC_TZNAME_MAX
    case _SC_TZNAME_MAX:
      return 255;
#endif
#ifdef _SC_ASYNCHRONOUS_IO
    case _SC_ASYNCHRONOUS_IO:
      return -1;
#endif
#ifdef _SC_MEMLOCK
    case _SC_MEMLOCK:
      return -1;
#endif
#ifdef _SC_MEMLOCK_RANGE
    case _SC_MEMLOCK_RANGE:
      return -1;
#endif
#ifdef _SC_MEMORY_PROTECTION
    case _SC_MEMORY_PROTECTION:
      return 200112;
#endif
#ifdef _SC_MESSAGE_PASSING
    case _SC_MESSAGE_PASSING:
      return -1;
#endif
#ifdef _SC_PRIORITIZED_IO
    case _SC_PRIORITIZED_IO:
      return -1;
#endif
#ifdef _SC_PRIORITY_SCHEDULING
    case _SC_PRIORITY_SCHEDULING:
      return -1;
#endif
#ifdef _SC_REALTIME_SIGNALS
    case _SC_REALTIME_SIGNALS:
      return -1;
#endif
#ifdef _SC_SEMAPHORES
    case _SC_SEMAPHORES:
      return -1;
#endif
#ifdef _SC_FSYNC
    case _SC_FSYNC:
      return 200112;
#endif
#ifdef _SC_SHARED_MEMORY_OBJECTS
    case _SC_SHARED_MEMORY_OBJECTS:
      return -1;
#endif
#ifdef _SC_SYNCHRONIZED_IO
    case _SC_SYNCHRONIZED_IO:
      return -1;
#endif
#ifdef _SC_TIMERS
    case _SC_TIMERS:
      return -1;
#endif
#ifdef _SC_AIO_LISTIO_MAX
    case _SC_AIO_LISTIO_MAX:
      return 90;
#endif
#ifdef _SC_AIO_MAX
    case _SC_AIO_MAX:
      return 90;
#endif
#ifdef _SC_AIO_PRIO_DELTA_MAX
    case _SC_AIO_PRIO_DELTA_MAX:
      return -1;
#endif
#ifdef _SC_DELAYTIMER_MAX
    case _SC_DELAYTIMER_MAX:
      return -1;
#endif
#ifdef _SC_MQ_OPEN_MAX
    case _SC_MQ_OPEN_MAX:
      return -1;
#endif
#ifdef _SC_MAPPED_FILES
    case _SC_MAPPED_FILES:
      return 200112;
#endif
#ifdef _SC_RTSIG_MAX
    case _SC_RTSIG_MAX:
      return -1;
#endif
#ifdef _SC_SEM_NSEMS_MAX
    case _SC_SEM_NSEMS_MAX:
      return 87381;
#endif
#ifdef _SC_SEM_VALUE_MAX
    case _SC_SEM_VALUE_MAX:
      return 32767;
#endif
#ifdef _SC_SIGQUEUE_MAX
    case _SC_SIGQUEUE_MAX:
      return -1;
#endif
#ifdef _SC_TIMER_MAX
    case _SC_TIMER_MAX:
      return -1;
#endif
#ifdef _SC_IOV_MAX
    case _SC_IOV_MAX:
      return 1024;
#endif
#ifdef _SC_GETGR_R_SIZE_MAX
    case _SC_GETGR_R_SIZE_MAX:
      return 4096;
#endif
#ifdef _SC_GETPW_R_SIZE_MAX
    case _SC_GETPW_R_SIZE_MAX:
      return 4096;
#endif
#ifdef _SC_LOGIN_NAME_MAX
    case _SC_LOGIN_NAME_MAX:
      return 255;
#endif
#ifdef _SC_THREAD_DESTRUCTOR_ITERATIONS
    case _SC_THREAD_DESTRUCTOR_ITERATIONS:
      return 4;
#endif
#ifdef _SC_THREAD_KEYS_MAX
    case _SC_THREAD_KEYS_MAX:
      return 512;
#endif
#ifdef _SC_THREAD_STACK_MIN
    case _SC_THREAD_STACK_MIN:
      return 8192;
#endif
#ifdef _SC_THREAD_THREADS_MAX
    case _SC_THREAD_THREADS_MAX:
      return -1;
#endif
#ifdef _SC_THREADS
    case _SC_THREADS:
      return 200112;
#endif
#ifdef _SC_TTY_NAME_MAX
    case _SC_TTY_NAME_MAX:
      return 255;
#endif
#ifdef _SC_THREAD_ATTR_STACKADDR
    case _SC_THREAD_ATTR_STACKADDR:
      return 200112;
#endif
#ifdef _SC_THREAD_ATTR_STACKSIZE
    case _SC_THREAD_ATTR_STACKSIZE:
      return 200112;
#endif
#ifdef _SC_THREAD_PRIORITY_SCHEDULING
    case _SC_THREAD_PRIORITY_SCHEDULING:
      return -1;
#endif
#ifdef _SC_THREAD_PRIO_INHERIT
    case _SC_THREAD_PRIO_INHERIT:
      return -1;
#endif
#ifdef _SC_THREAD_PRIO_PROTECT
    case _SC_THREAD_PRIO_PROTECT:
      return -1;
#endif
#ifdef _SC_THREAD_PROCESS_SHARED
    case _SC_THREAD_PROCESS_SHARED:
      return 200112;
#endif
#ifdef _SC_THREAD_SAFE_FUNCTIONS
    case _SC_THREAD_SAFE_FUNCTIONS:
      return 200112;
#endif
#ifdef _SC_HOST_NAME_MAX
    case _SC_HOST_NAME_MAX:
      return 255;
#endif
#ifdef _SC_PASS_MAX
    case _SC_PASS_MAX:
      return 128;
#endif
#ifdef _SC_XOPEN_VERSION
    case _SC_XOPEN_VERSION:
      return 600;
#endif
#ifdef _SC_XOPEN_UNIX
    case _SC_XOPEN_UNIX:
      return 1;
#endif
#ifdef _SC_XOPEN_CRYPT
    case _SC_XOPEN_CRYPT:
      return 1;
#endif
#ifdef _SC_XOPEN_ENH_I18N
    case _SC_XOPEN_ENH_I18N:
      return 1;
#endif
#ifdef _SC_XOPEN_SHM
    case _SC_XOPEN_SHM:
      return 1;
#endif
#ifdef _SC_ATEXIT_MAX
    case _SC_ATEXIT_MAX:
      return 2147483647;
#endif
#ifdef _SC_2_PBS
    case _SC_2_PBS:
      return -1;
#endif
#ifdef _SC_ADVISORY_INFO
    case _SC_ADVISORY_INFO:
      return -1;
#endif
#ifdef _SC_BARRIERS
    case _SC_BARRIERS:
      return -1;
#endif
#ifdef _SC_CLOCK_SELECTION
    case _SC_CLOCK_SELECTION:
      return -1;
#endif
#ifdef _SC_CPUTIME
    case _SC_CPUTIME:
      return -1;
#endif
#ifdef _SC_FILE_LOCKING
    case _SC_FILE_LOCKING:
      return 4096;
#endif
#ifdef _SC_MONOTONIC_CLOCK
    case _SC_MONOTONIC_CLOCK:
      return -1;
#endif
#ifdef _SC_READER_WRITER_LOCKS
    case _SC_READER_WRITER_LOCKS:
      return 200112;
#endif
#ifdef _SC_SHELL
    case _SC_SHELL:
      return 200112;
#endif
#ifdef _SC_SPAWN
    case _SC_SPAWN:
      return 200112;
#endif
#ifdef _SC_SPIN_LOCKS
    case _SC_SPIN_LOCKS:
      return -1;
#endif
#ifdef _SC_THREAD_CPUTIME
    case _SC_THREAD_CPUTIME:
      return -1;
#endif
#ifdef _SC_TIMEOUTS
    case _SC_TIMEOUTS:
      return -1;
#endif
#ifdef _SC_TYPED_MEMORY_OBJECTS
    case _SC_TYPED_MEMORY_OBJECTS:
      return -1;
#endif
#ifdef _SC_IPV6
    case _SC_IPV6:
      return 200112;
#endif
#ifdef _SC_RAW_SOCKETS
    case _SC_RAW_SOCKETS:
      return -1;
#endif
#ifdef _SC_SS_REPL_MAX
    case _SC_SS_REPL_MAX:
      return 4;
#endif
#ifdef _SC_TRACE
    case _SC_TRACE:
      return -1;
#endif
#ifdef _SC_SYMLOOP_MAX
    case _SC_SYMLOOP_MAX:
      return 32;
#endif
#ifdef _SC_V6_ILP32_OFF32
    case _SC_V6_ILP32_OFF32:
      return -1;
#endif
#ifdef _SC_V6_LP64_OFF64
    case _SC_V6_LP64_OFF64:
      return 1;
#endif
#ifdef _SC_XOPEN_STREAMS
    case _SC_XOPEN_STREAMS:
      return -1;
#endif
  }
  errno = EINVAL;
  return -1;
}

/* The values for a directory on APFS; the file system is not looked at. A name that macOS rejects for this
   file fails with EINVAL. */
static long pathconf_value(int name) {
  switch (name) {
#ifdef _PC_LINK_MAX
    case _PC_LINK_MAX:
      return 32767;
#endif
#ifdef _PC_MAX_CANON
    case _PC_MAX_CANON:
      return (errno = EINVAL, -1);
#endif
#ifdef _PC_MAX_INPUT
    case _PC_MAX_INPUT:
      return (errno = EINVAL, -1);
#endif
#ifdef _PC_NAME_MAX
    case _PC_NAME_MAX:
      return 255;
#endif
#ifdef _PC_PATH_MAX
    case _PC_PATH_MAX:
      return 1024;
#endif
#ifdef _PC_PIPE_BUF
    case _PC_PIPE_BUF:
      return 512;
#endif
#ifdef _PC_CHOWN_RESTRICTED
    case _PC_CHOWN_RESTRICTED:
      return 200112;
#endif
#ifdef _PC_NO_TRUNC
    case _PC_NO_TRUNC:
      return 200112;
#endif
#ifdef _PC_VDISABLE
    case _PC_VDISABLE:
      return (errno = EINVAL, -1);
#endif
#ifdef _PC_NAME_CHARS_MAX
    case _PC_NAME_CHARS_MAX:
      return 255;
#endif
#ifdef _PC_CASE_SENSITIVE
    case _PC_CASE_SENSITIVE: /* unlike the usual APFS volume, a host file system has two files for "a" and "A" */
      return 1;
#endif
#ifdef _PC_CASE_PRESERVING
    case _PC_CASE_PRESERVING:
      return 1;
#endif
#ifdef _PC_FILESIZEBITS
    case _PC_FILESIZEBITS:
      return 56;
#endif
#ifdef _PC_MIN_HOLE_SIZE
    case _PC_MIN_HOLE_SIZE:
      return 4096;
#endif
#ifdef _PC_SYNC_IO
    case _PC_SYNC_IO:
      return 0;
#endif
#ifdef _PC_ASYNC_IO
    case _PC_ASYNC_IO:
      return 1;
#endif
#ifdef _PC_PRIO_IO
    case _PC_PRIO_IO:
      return 0;
#endif
#ifdef _PC_SYMLINK_MAX
    case _PC_SYMLINK_MAX:
      return 255;
#endif
#ifdef _PC_2_SYMLINKS
    case _PC_2_SYMLINKS:
      return 1;
#endif
#ifdef _PC_ALLOC_SIZE_MIN
    case _PC_ALLOC_SIZE_MIN:
      return 1;
#endif
#ifdef _PC_REC_INCR_XFER_SIZE
    case _PC_REC_INCR_XFER_SIZE:
      return 4096;
#endif
#ifdef _PC_REC_MAX_XFER_SIZE
    case _PC_REC_MAX_XFER_SIZE:
      return 65536;
#endif
#ifdef _PC_REC_MIN_XFER_SIZE
    case _PC_REC_MIN_XFER_SIZE:
      return 4096;
#endif
#ifdef _PC_REC_XFER_ALIGN
    case _PC_REC_XFER_ALIGN:
      return 4096;
#endif
  }
  errno = EINVAL;
  return -1;
}

long pathconf(const char* path, int name) {
  struct stat st;

  if (stat(path, &st))
    return -1;
  return pathconf_value(name);
}

long fpathconf(int fd, int name) {
  struct stat st;

  if (fstat(fd, &st))
    return -1;
  return pathconf_value(name);
}

size_t confstr(int name, char* buf, size_t len) {
  const char* s;

  switch (name) {
    case _CS_PATH:
      s = "/usr/bin:/bin:/usr/sbin:/sbin";
      break;
    case _CS_DARWIN_USER_DIR:
    case _CS_DARWIN_USER_TEMP_DIR:
    case _CS_DARWIN_USER_CACHE_DIR:
      s = "/tmp/";
      break;
#ifdef _CS_XBS5_ILP32_OFF32_CFLAGS
    case _CS_XBS5_ILP32_OFF32_CFLAGS:
    case _CS_XBS5_ILP32_OFF32_LDFLAGS:
    case _CS_XBS5_ILP32_OFF32_LIBS:
    case _CS_XBS5_ILP32_OFFBIG_CFLAGS:
    case _CS_XBS5_ILP32_OFFBIG_LDFLAGS:
    case _CS_XBS5_ILP32_OFFBIG_LIBS:
    case _CS_XBS5_LP64_OFF64_LIBS:
    case _CS_XBS5_LPBIG_OFFBIG_LIBS:
      s = "";
      break;
    case _CS_XBS5_LP64_OFF64_CFLAGS:
    case _CS_XBS5_LP64_OFF64_LDFLAGS:
    case _CS_XBS5_LPBIG_OFFBIG_CFLAGS:
    case _CS_XBS5_LPBIG_OFFBIG_LDFLAGS:
      s = "-W 64";
      break;
#endif
#ifdef _CS_POSIX_V6_ILP32_OFF32_CFLAGS
    case _CS_POSIX_V6_ILP32_OFF32_CFLAGS:
    case _CS_POSIX_V6_ILP32_OFF32_LDFLAGS:
    case _CS_POSIX_V6_ILP32_OFF32_LIBS:
    case _CS_POSIX_V6_ILP32_OFFBIG_CFLAGS:
    case _CS_POSIX_V6_ILP32_OFFBIG_LDFLAGS:
    case _CS_POSIX_V6_ILP32_OFFBIG_LIBS:
      s = "";
      break;
    case _CS_POSIX_V6_LP64_OFF64_CFLAGS:
    case _CS_POSIX_V6_LP64_OFF64_LDFLAGS:
    case _CS_POSIX_V6_LPBIG_OFFBIG_CFLAGS:
    case _CS_POSIX_V6_LPBIG_OFFBIG_LDFLAGS:
      s = "-W 64";
      break;
    case _CS_POSIX_V6_LP64_OFF64_LIBS:
    case _CS_POSIX_V6_LPBIG_OFFBIG_LIBS:
      s = "";
      break;
    case _CS_POSIX_V6_WIDTH_RESTRICTED_ENVS:
      s = "_POSIX_V6_LP64_OFF64";
      break;
#endif
    default:
      errno = EINVAL;
      return 0;
  }

  size_t n = strlen(s) + 1;

  if (len) {
    size_t k = n < len ? n : len - 1;

    memcpy(buf, s, k);
    buf[k] = 0;
  }
  return n;
}
