/* The CPU time of a busy loop shows in times(), getrusage(), clock() and the CPU time clocks. The output is that of macOS 26. */
#include <mach/mach.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/times.h>
#include <time.h>

static volatile unsigned sink;

static double wall(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static void burn(double seconds) {
  double end = wall() + seconds;
  while (wall() < end)
    for (int i = 0; i < 1000000; i++)
      sink += i;
}

static double user_time(int who) {
  struct rusage u;
  getrusage(who, &u);
  return u.ru_utime.tv_sec + u.ru_utime.tv_usec / 1e6;
}

static double cpu(clockid_t id) {
  struct timespec t;
  clock_gettime(id, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

int main(void) {
  struct tms a, b;
  double u = user_time(RUSAGE_SELF), p = cpu(CLOCK_PROCESS_CPUTIME_ID), th = cpu(CLOCK_THREAD_CPUTIME_ID);
  clock_t c = clock();
  times(&a);
  burn(1.0);
  times(&b);
  printf("times: %d\n", b.tms_utime - a.tms_utime >= 20);
  printf("getrusage: %d\n", user_time(RUSAGE_SELF) - u >= 0.2);
  printf("clock: %d\n", (double)(clock() - c) / CLOCKS_PER_SEC >= 0.2);
  printf("process clock: %d\n", cpu(CLOCK_PROCESS_CPUTIME_ID) - p >= 0.2);
  printf("thread clock: %d\n", cpu(CLOCK_THREAD_CPUTIME_ID) - th >= 0.2);
  return 0;
}
