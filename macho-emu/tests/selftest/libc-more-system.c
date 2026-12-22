// pthread_attr_setstackaddr and getstackaddr, pthread_mach_thread_np, the proc_list*pids calls, the I/O policies,
// gethostid, getdomainname, adjtime, sbrk and brk. The exit code is the number of the first check that fails.
#include <TargetConditionals.h>
#include <errno.h>
#include <mach/mach.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <unistd.h>

#if __has_include(<libproc.h>) // only the macOS SDK declares the process lists
#include <libproc.h>
#define HAVE_LIBPROC 1
#endif

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed (errno %d)\n", n, errno); return n; } } while (0)

static void* thread(void* a) {
  int bad = 0;

  (void)a;
  bad |= pthread_mach_thread_np(pthread_self()) != mach_thread_self();
  bad |= getiopolicy_np(0, 1) != 0; // the thread's own, not the process's
  bad |= setiopolicy_np(0, 1, 3) != 0 || getiopolicy_np(0, 1) != 3;
  return (void*)(long)bad;
}

int main(void) {
  pthread_attr_t attr;
  pthread_t t;
  void *p = &t, *result;
  size_t size;
  int pids[64], count, i, found;
  char name[8];
  struct timeval old;

  CHECK(pthread_attr_init(&attr) == 0);
  CHECK(pthread_attr_getstackaddr(&attr, &p) == 0 && p == 0);
  CHECK(pthread_attr_setstackaddr(&attr, (void*)0x10000000) == 0);
  CHECK(pthread_attr_getstackaddr(&attr, &p) == 0 && p == (void*)0x10000000);
  CHECK(pthread_attr_setstackaddr(&attr, (void*)0x10000003) == EINVAL);
  CHECK(pthread_attr_setstack(&attr, (void*)0x20000000, 1 << 20) == 0);
  CHECK(pthread_attr_getstackaddr(&attr, &p) == 0 && p == (void*)0x20100000);
  CHECK(pthread_attr_getstack(&attr, &p, &size) == 0 && p == (void*)0x20000000 && size == 1 << 20);
  CHECK(pthread_mach_thread_np(pthread_self()) == mach_thread_self());
  CHECK(pthread_mach_thread_np(0) == 0);

  CHECK(setiopolicy_np(0, 0, 5) == 0 && getiopolicy_np(0, 0) == 5);
  CHECK(pthread_create(&t, 0, thread, 0) == 0);
  CHECK(pthread_join(t, &result) == 0 && result == 0);
  CHECK(getiopolicy_np(0, 0) == 5 && getiopolicy_np(0, 1) == 0);
  CHECK(setiopolicy_np(0, 0, 1) == 0 && getiopolicy_np(0, 0) == 0);
  CHECK(getiopolicy_np(0, 2) == 4 && getiopolicy_np(3, 0) == 2 && getiopolicy_np(3, 1) == 0);
  CHECK(setiopolicy_np(3, 0, 0) == 0 && getiopolicy_np(3, 0) == 1);
  errno = 0;
  CHECK(setiopolicy_np(1, 0, 1) == -1 && errno == EPERM);
  errno = 0;
  CHECK(setiopolicy_np(7, 0, -1) == -1 && errno == EPERM);
  errno = 0;
  CHECK(setiopolicy_np(0, 0, 6) == -1 && errno == EINVAL);
  errno = 0;
  CHECK(setiopolicy_np(0, 7, 1) == -1 && errno == EINVAL);
  errno = 0;
  CHECK(getiopolicy_np(1, 1) == -1 && errno == EINVAL);

#ifdef HAVE_LIBPROC
  pid_t child = fork();
  if (child == 0) {
    sleep(30);
    _exit(0);
  }
  if (child > 0) { // not every run can fork
    count = proc_listchildpids(getpid(), pids, sizeof pids);
    for (i = 0, found = 0; i < count; i++) // the emulator's helper process is a child too
      found += pids[i] == child;
    CHECK(count >= 1 && found == 1);
    CHECK(proc_listallpids(0, 0) >= 2);
    CHECK(proc_listchildpids(getpid(), 0, 0) >= 2);
    count = proc_listallpids(pids, sizeof pids);
    for (i = 0, found = 0; i < count; i++)
      found += pids[i] == child || pids[i] == getpid();
    CHECK(count >= 2 && (found == 2 || count == 64));
    CHECK(proc_listpgrppids(getpgrp(), pids, sizeof pids) >= 2);
    CHECK(proc_listpgrppids(999999, pids, sizeof pids) == 0);
    errno = 0;
    CHECK(proc_listallpids(pids, 3) == 0 && errno == ENOMEM);
    CHECK(proc_listallpids(pids, 8) == 2);
    kill(child, SIGKILL);
  }
#endif

  CHECK(gethostid() == 0);
  name[0] = 'x';
  CHECK(getdomainname(name, sizeof name) == 0 && name[0] == 0);
  errno = 0;
  CHECK(getdomainname(name, 0) == -1 && errno == ENOMEM);
  errno = 0;
  CHECK(adjtime(0, &old) == -1 && errno == EPERM);
#if !TARGET_OS_WATCH // watchOS marks sbrk and brk unavailable
  {
    char* base = sbrk(0);
    long total = 0;

    CHECK(base != (char*)-1);
    CHECK(sbrk(100) == base && sbrk(0) == base + 100);
    base[99] = 1;
    CHECK(sbrk(-50) == base + 100 && sbrk(0) == base + 100);
    errno = 0;
    CHECK(brk(base + 1000) == (void*)-1 && errno == ENOMEM);
    while (sbrk(65536) != (void*)-1 && total < 1 << 30)
      total += 65536;
    CHECK(total == 63 * 65536 && errno == ENOMEM);
  }
#endif
  return 0;
}
