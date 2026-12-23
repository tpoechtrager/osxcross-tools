// sysconf, pathconf, fpathconf and confstr. The expected output, libc-conf.expected, is from macOS 26. Values that depend on
// the machine (open files, child processes, memory, CPUs, user directories) are not printed.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define S(x) {#x, x}

int main(void)
{
  errno = 0;
  printf("getpagesize == sysconf(_SC_PAGESIZE): %d\n", sysconf(_SC_PAGESIZE) == getpagesize());
  long cpus = sysconf(_SC_NPROCESSORS_ONLN);
  printf("cpus conf == onln > 0: %d\n", sysconf(_SC_NPROCESSORS_CONF) == cpus && cpus > 0);
  printf("phys pages > 0: %d\n", sysconf(_SC_PHYS_PAGES) > 0);
  printf("open max > 2: %d\n", sysconf(_SC_OPEN_MAX) > 2);
  struct { const char *n; int v; } sc[] = {
#define S(x) {#x, x}
    S(_SC_ARG_MAX), S(_SC_CHILD_MAX), S(_SC_CLK_TCK), S(_SC_NGROUPS_MAX), S(_SC_OPEN_MAX), S(_SC_JOB_CONTROL), S(_SC_SAVED_IDS), S(_SC_VERSION),
    S(_SC_BC_BASE_MAX), S(_SC_BC_DIM_MAX), S(_SC_BC_SCALE_MAX), S(_SC_BC_STRING_MAX), S(_SC_COLL_WEIGHTS_MAX), S(_SC_EXPR_NEST_MAX), S(_SC_LINE_MAX), S(_SC_RE_DUP_MAX), S(_SC_2_VERSION), S(_SC_2_C_BIND), S(_SC_2_C_DEV), S(_SC_2_CHAR_TERM), S(_SC_2_FORT_DEV), S(_SC_2_FORT_RUN), S(_SC_2_LOCALEDEF), S(_SC_2_SW_DEV), S(_SC_2_UPE),
    S(_SC_STREAM_MAX), S(_SC_TZNAME_MAX), S(_SC_ASYNCHRONOUS_IO), S(_SC_PAGESIZE), S(_SC_MEMLOCK), S(_SC_MEMLOCK_RANGE), S(_SC_MEMORY_PROTECTION), S(_SC_MESSAGE_PASSING), S(_SC_PRIORITIZED_IO), S(_SC_PRIORITY_SCHEDULING), S(_SC_REALTIME_SIGNALS), S(_SC_SEMAPHORES), S(_SC_FSYNC), S(_SC_SHARED_MEMORY_OBJECTS), S(_SC_SYNCHRONIZED_IO), S(_SC_TIMERS),
    S(_SC_AIO_LISTIO_MAX), S(_SC_AIO_MAX), S(_SC_AIO_PRIO_DELTA_MAX), S(_SC_DELAYTIMER_MAX), S(_SC_MQ_OPEN_MAX), S(_SC_MAPPED_FILES), S(_SC_RTSIG_MAX), S(_SC_SEM_NSEMS_MAX), S(_SC_SEM_VALUE_MAX), S(_SC_SIGQUEUE_MAX), S(_SC_TIMER_MAX), S(_SC_IOV_MAX), S(_SC_NPROCESSORS_CONF), S(_SC_NPROCESSORS_ONLN),
    S(_SC_GETGR_R_SIZE_MAX), S(_SC_GETPW_R_SIZE_MAX), S(_SC_LOGIN_NAME_MAX), S(_SC_THREAD_DESTRUCTOR_ITERATIONS), S(_SC_THREAD_KEYS_MAX), S(_SC_THREAD_STACK_MIN), S(_SC_THREAD_THREADS_MAX), S(_SC_THREADS), S(_SC_TTY_NAME_MAX), S(_SC_THREAD_ATTR_STACKADDR), S(_SC_THREAD_ATTR_STACKSIZE), S(_SC_THREAD_PRIORITY_SCHEDULING), S(_SC_THREAD_PRIO_INHERIT), S(_SC_THREAD_PRIO_PROTECT), S(_SC_THREAD_PROCESS_SHARED), S(_SC_THREAD_SAFE_FUNCTIONS),
    S(_SC_HOST_NAME_MAX), S(_SC_PASS_MAX), S(_SC_XOPEN_VERSION), S(_SC_XOPEN_UNIX), S(_SC_XOPEN_CRYPT), S(_SC_XOPEN_ENH_I18N), S(_SC_XOPEN_SHM), S(_SC_ATEXIT_MAX), S(_SC_2_PBS), S(_SC_ADVISORY_INFO), S(_SC_BARRIERS), S(_SC_CLOCK_SELECTION), S(_SC_CPUTIME), S(_SC_FILE_LOCKING), S(_SC_MONOTONIC_CLOCK), S(_SC_READER_WRITER_LOCKS), S(_SC_SHELL), S(_SC_SPAWN), S(_SC_SPIN_LOCKS), S(_SC_THREAD_CPUTIME), S(_SC_TIMEOUTS), S(_SC_TYPED_MEMORY_OBJECTS), S(_SC_IPV6), S(_SC_RAW_SOCKETS), S(_SC_SS_REPL_MAX), S(_SC_TRACE), S(_SC_SYMLOOP_MAX), S(_SC_V6_ILP32_OFF32), S(_SC_V6_LP64_OFF64), S(_SC_VERSION), S(_SC_XOPEN_STREAMS), S(_SC_PHYS_PAGES),
  };
  for (unsigned i = 0; i < sizeof sc / sizeof *sc; i++) {
    errno = 0; long v = sysconf(sc[i].v);
    if (sc[i].v == _SC_PHYS_PAGES || sc[i].v == _SC_NPROCESSORS_CONF || sc[i].v == _SC_NPROCESSORS_ONLN || sc[i].v == _SC_PAGESIZE || sc[i].v == _SC_OPEN_MAX || sc[i].v == _SC_CHILD_MAX)
      continue;
    printf("sysconf %s -> %ld errno %d\n", sc[i].n, v, errno);
  }
  errno = 0; printf("sysconf(9999) -> %ld errno %d\n", sysconf(9999), errno);
  errno = 0; printf("sysconf(-1) -> %ld errno %d\n", sysconf(-1), errno);
  /* pathconf */
  struct { const char *n; int v; } pc[] = { S(_PC_LINK_MAX), S(_PC_MAX_CANON), S(_PC_MAX_INPUT), S(_PC_NAME_MAX), S(_PC_PATH_MAX), S(_PC_PIPE_BUF), S(_PC_CHOWN_RESTRICTED), S(_PC_NO_TRUNC), S(_PC_VDISABLE), S(_PC_FILESIZEBITS), S(_PC_SYNC_IO), S(_PC_ASYNC_IO), S(_PC_PRIO_IO), S(_PC_SYMLINK_MAX), S(_PC_2_SYMLINKS), S(_PC_ALLOC_SIZE_MIN), S(_PC_REC_INCR_XFER_SIZE), S(_PC_REC_MAX_XFER_SIZE), S(_PC_REC_MIN_XFER_SIZE), S(_PC_REC_XFER_ALIGN) };
  for (unsigned i = 0; i < sizeof pc / sizeof *pc; i++) { errno = 0; long v = pathconf("/tmp", pc[i].v); printf("pathconf(/tmp, %s) -> %ld errno %d\n", pc[i].n, v, errno); }
  errno = 0; printf("pathconf(/nonexistent) -> %ld errno %d\n", pathconf("/nonexistent", _PC_NAME_MAX), errno);
  errno = 0; printf("pathconf bad name -> %ld errno %d\n", pathconf("/tmp", 9999), errno);
  errno = 0; printf("fpathconf(0, NAME_MAX) errno: %ld\n", fpathconf(1, _PC_PIPE_BUF) > 0 ? 1L : 0L);
  errno = 0; printf("fpathconf(-1) -> %ld errno %d\n", fpathconf(-1, _PC_NAME_MAX), errno);
  /* confstr */
  struct { const char *n; int v; } cs[] = { S(_CS_PATH), S(_CS_DARWIN_USER_DIR), S(_CS_DARWIN_USER_TEMP_DIR), S(_CS_DARWIN_USER_CACHE_DIR), S(_CS_POSIX_V6_ILP32_OFF32_CFLAGS), S(_CS_POSIX_V6_LP64_OFF64_CFLAGS), S(_CS_POSIX_V6_WIDTH_RESTRICTED_ENVS), S(_CS_XBS5_LP64_OFF64_CFLAGS) };
  char b[256];
  for (unsigned i = 0; i < sizeof cs / sizeof *cs; i++) { errno = 0; size_t v = confstr(cs[i].v, b, sizeof b); if (i < 1 || i > 3) printf("confstr %s -> %zu errno %d [%s]\n", cs[i].n, v, errno, v ? b : ""); }
  errno = 0; { size_t v = confstr(_CS_PATH, 0, 0); printf("confstr(_CS_PATH,NULL,0) -> %zu\n", v); }
  errno = 0; { size_t v = confstr(_CS_PATH, b, 4); printf("confstr(_CS_PATH,b,4) -> %zu [%s]\n", v, b); }
  errno = 0; { size_t v = confstr(9999, b, 4); printf("confstr(9999) -> %zu errno %d\n", v, errno); }
  return 0;
}
