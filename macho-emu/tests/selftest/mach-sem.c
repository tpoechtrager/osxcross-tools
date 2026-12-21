/* Mach semaphores: counts, timeouts, signal_all, destroy, and waiting threads (real or green). */
#include <mach/mach.h>
#include <mach/semaphore.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <unistd.h>

static int fails;

#define CHECK(cond)                                           \
  do {                                                        \
    if (!(cond)) {                                            \
      printf("mach-sem: line %d: %s\n", __LINE__, #cond);     \
      fails++;                                                \
    }                                                         \
  } while (0)

static long long now_ms(void) {
  struct timeval tv;

  gettimeofday(&tv, 0);
  return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static semaphore_t sem, ping, pong, start_sem;
static volatile int consumed, woken, terminated, rounds;

static void* consumer(void* arg) {
  for (int i = 0; i < (int)(long)arg; i++) {
    if (semaphore_wait(sem) == KERN_SUCCESS)
      __sync_fetch_and_add(&consumed, 1);
  }

  return 0;
}

static void* waiter(void* arg) {
  kern_return_t r;

  (void)arg;
  semaphore_signal(start_sem);
  r = semaphore_wait(sem);

  if (r == KERN_SUCCESS)
    __sync_fetch_and_add(&woken, 1);
  else if (r == KERN_TERMINATED)
    __sync_fetch_and_add(&terminated, 1);

  return 0;
}

static void* ponger(void* arg) {
  for (int i = 0; i < (int)(long)arg; i++) {
    semaphore_wait(ping);
    __sync_fetch_and_add(&rounds, 1);
    semaphore_signal(pong);
  }

  return 0;
}

int main(void) {
  task_t task = mach_task_self();
  pthread_t th[8];
  long long t0;
  mach_timespec_t ts;

  /* counts */
  CHECK(semaphore_create(task, &sem, SYNC_POLICY_FIFO, 2) == KERN_SUCCESS);
  CHECK(semaphore_wait(sem) == KERN_SUCCESS && semaphore_wait(sem) == KERN_SUCCESS);
  ts.tv_sec = 0;
  ts.tv_nsec = 0;
  CHECK(semaphore_timedwait(sem, ts) == KERN_OPERATION_TIMED_OUT); /* empty, no wait */
  CHECK(semaphore_signal(sem) == KERN_SUCCESS && semaphore_timedwait(sem, ts) == KERN_SUCCESS);

  /* timeout */
  ts.tv_sec = 0;
  ts.tv_nsec = 80 * 1000000;
  t0 = now_ms();
  CHECK(semaphore_timedwait(sem, ts) == KERN_OPERATION_TIMED_OUT);
  CHECK(now_ms() - t0 >= 70 && now_ms() - t0 < 3000);
  ts.tv_nsec = 1000000000;
  CHECK(semaphore_timedwait(sem, ts) == KERN_INVALID_VALUE);

  /* wrong arguments */
  CHECK(semaphore_signal(0x12345) == KERN_INVALID_ARGUMENT);
  CHECK(semaphore_wait(0) == KERN_INVALID_ARGUMENT);
  {
    semaphore_t bad;

    CHECK(semaphore_create(task, &bad, SYNC_POLICY_FIFO, -1) == KERN_INVALID_ARGUMENT);
  }

  /* 4 consumers, 4 * 50 signals */
  for (int i = 0; i < 4; i++)
    CHECK(pthread_create(&th[i], 0, consumer, (void*)50L) == 0);
  for (int i = 0; i < 200; i++) {
    CHECK(semaphore_signal(sem) == KERN_SUCCESS);
    if (i % 17 == 0)
      usleep(1000);
  }

  for (int i = 0; i < 4; i++)
    pthread_join(th[i], 0);
  CHECK(consumed == 200);
  CHECK(semaphore_timedwait(sem, (mach_timespec_t){0, 1000000}) == KERN_OPERATION_TIMED_OUT);

  /* signal_all wakes the waiters and leaves no count behind */
  CHECK(semaphore_create(task, &start_sem, SYNC_POLICY_FIFO, 0) == KERN_SUCCESS);
  for (int i = 0; i < 3; i++)
    CHECK(pthread_create(&th[i], 0, waiter, 0) == 0);
  for (int i = 0; i < 3; i++)
    CHECK(semaphore_wait(start_sem) == KERN_SUCCESS);
  usleep(100000);
  CHECK(semaphore_signal_all(sem) == KERN_SUCCESS);
  for (int i = 0; i < 3; i++)
    pthread_join(th[i], 0);
  CHECK(woken == 3);
  CHECK(semaphore_timedwait(sem, (mach_timespec_t){0, 1000000}) == KERN_OPERATION_TIMED_OUT);

  /* destroying a semaphore ends the waits with KERN_TERMINATED */
  for (int i = 0; i < 2; i++)
    CHECK(pthread_create(&th[i], 0, waiter, 0) == 0);
  for (int i = 0; i < 2; i++)
    CHECK(semaphore_wait(start_sem) == KERN_SUCCESS);
  usleep(100000);
  CHECK(semaphore_destroy(task, sem) == KERN_SUCCESS);
  for (int i = 0; i < 2; i++)
    pthread_join(th[i], 0);
  CHECK(terminated == 2);
  CHECK(semaphore_wait(sem) == KERN_TERMINATED && semaphore_signal(sem) == KERN_TERMINATED);

  /* ping-pong with semaphore_wait_signal */
  CHECK(semaphore_create(task, &ping, SYNC_POLICY_FIFO, 0) == KERN_SUCCESS);
  CHECK(semaphore_create(task, &pong, SYNC_POLICY_FIFO, 0) == KERN_SUCCESS);
  CHECK(pthread_create(&th[0], 0, ponger, (void*)500L) == 0);
  for (int i = 0; i < 500; i++)
    CHECK(semaphore_wait_signal(pong, ping) == KERN_SUCCESS);
  pthread_join(th[0], 0);
  CHECK(rounds == 500);

  if (!fails)
    puts("mach-sem: ok");
  return fails != 0;
}
