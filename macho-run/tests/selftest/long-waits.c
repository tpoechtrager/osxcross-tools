/* Waits longer than the microseconds of a 32-bit program hold (71 minutes), and than one wait of the C library takes
   (35 minutes): 3600 s and 30 days end at their deadline, and a signal in between leaves the right time. Only for
   green threads and Unicorn, whose clock jumps ahead. FIXED=1: with --fixed-clock, only what each call returns. */
#include <dispatch/dispatch.h>
#include <errno.h>
#include <mach/mach.h>
#include <mach/semaphore.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

extern int __ulock_wait(uint32_t op, void* addr, uint64_t value, uint32_t us);
extern int os_sync_wait_on_address_with_timeout(void* addr, uint64_t value, size_t size, uint32_t flags,
                                                uint32_t clock, uint64_t ns);

#define DAYS30 (30 * 86400)

static int fixed, failed;
static double t0;
static volatile sig_atomic_t alarms;

static double mono(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

static void start(void) {
  t0 = mono();
}

static void check(const char* what, int ok, double want) {
  double used = mono() - t0;
  if (!ok || (!fixed && (used < want - 1 || used > want + 5))) {
    printf("%s: %s after %.1f s, wanted %.0f\n", what, ok ? "ended" : "wrong result", used, want);
    failed = 1;
  }
}

static void on_alarm(int sig) {
  (void)sig;
  alarms++;
}

static struct timespec after(long seconds) {
  struct timeval tv;
  gettimeofday(&tv, 0);
  struct timespec ts = {.tv_sec = tv.tv_sec + seconds, .tv_nsec = tv.tv_usec * 1000};
  return ts;
}

static void sleeps(long s) {
  start();
  check("sleep", sleep((unsigned)s) == 0, (double)s);
  struct timespec ts = {.tv_sec = s}, rem = {1, 1};
  start();
  check("nanosleep", nanosleep(&ts, &rem) == 0, (double)s);
}

static void conditions(long s) {
  static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
  static pthread_cond_t c = PTHREAD_COND_INITIALIZER;
  pthread_mutex_lock(&m);
  struct timespec ts = after(s), rel = {.tv_sec = s};
  start();
  check("cond_timedwait", pthread_cond_timedwait(&c, &m, &ts) == ETIMEDOUT, (double)s);
  start();
  check("cond_timedwait_relative_np", pthread_cond_timedwait_relative_np(&c, &m, &rel) == ETIMEDOUT, (double)s);
  pthread_mutex_unlock(&m);
}

static void semaphores(long s) {
  semaphore_t sem;
  semaphore_create(mach_task_self(), &sem, SYNC_POLICY_FIFO, 0);
  mach_timespec_t t = {.tv_sec = (unsigned)s};
  start();
  check("semaphore_timedwait", semaphore_timedwait(sem, t) == KERN_OPERATION_TIMED_OUT, (double)s);
  semaphore_destroy(mach_task_self(), sem);
}

static void addresses(void) {
  uint32_t word = 0;
  start(); /* ULF_NO_ERRNO | UL_COMPARE_AND_WAIT */
  check("ulock", __ulock_wait(0x01000001, &word, 0, 4000000000u) == -ETIMEDOUT, 4000);
  start();
  check("os_sync", os_sync_wait_on_address_with_timeout(&word, 0, 4, 0, 32, 3600ull * NSEC_PER_SEC) == -1 &&
                       errno == ETIMEDOUT, 3600);
}

static void dispatch(long s) {
  dispatch_semaphore_t sem = dispatch_semaphore_create(0);
  start();
  check("dispatch_semaphore_wait",
        dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, s * (int64_t)NSEC_PER_SEC)) != 0, (double)s);
  dispatch_group_t g = dispatch_group_create();
  dispatch_group_enter(g);
  start();
  check("dispatch_group_wait",
        dispatch_group_wait(g, dispatch_time(DISPATCH_TIME_NOW, s * (int64_t)NSEC_PER_SEC)) != 0, (double)s);
  dispatch_group_leave(g);
  start();
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, s * (int64_t)NSEC_PER_SEC), dispatch_get_global_queue(0, 0), ^{
    dispatch_semaphore_signal(sem);
  });
  check("dispatch_after", dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER) == 0, (double)s);
}

static void interrupted(void) {
  signal(SIGALRM, on_alarm);
  alarm(5000);
  start();
  unsigned left = sleep(DAYS30);
  check("interrupted sleep", left + 1 >= DAYS30 - 5000 && left <= DAYS30 - 5000 + 1, 5000);

  struct timespec ts = {.tv_sec = DAYS30}, rem = {0, 0};
  alarm(5000);
  start();
  int r = nanosleep(&ts, &rem);
  check("interrupted nanosleep", r == -1 && errno == EINTR && rem.tv_sec >= DAYS30 - 5001 && rem.tv_sec <= DAYS30 - 5000,
        5000);

  static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
  static pthread_cond_t c = PTHREAD_COND_INITIALIZER;
  pthread_mutex_lock(&m);
  struct timespec dl = after(10000);
  int before = alarms;
  alarm(5000);
  start();
  /* A signal does not end a condition wait, or only as a wake-up without a reason. */
  do {
    r = pthread_cond_timedwait(&c, &m, &dl);
  } while (r == 0);
  check("cond_timedwait with a signal", r == ETIMEDOUT && alarms == before + 1, 10000);
  pthread_mutex_unlock(&m);
}

int main(void) {
  fixed = getenv("FIXED") != 0;
  static const long times[] = {3600, DAYS30};
  for (int i = 0; i < 2; i++) {
    sleeps(times[i]);
    conditions(times[i]);
    semaphores(times[i]);
    if (!fixed)
      dispatch(times[i]);
  }
  start();
  check("usleep", usleep(3000000000u) == 0, 3000);
  addresses();
  if (!fixed)
    interrupted();
  puts(failed ? "failed" : "ok");
  return failed;
}
