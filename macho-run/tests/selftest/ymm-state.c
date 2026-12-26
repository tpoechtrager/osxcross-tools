/* The upper halves of the YMM registers of a program survive a signal handler that runs the AVX2 code of memcpy, and
   the switch to another thread. Several threads keep values in ymm0 to ymm14 while a timer raises signals. x86_64 with
   AVX2 only (--native). */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#ifndef __x86_64__
int main(void) {
  return 0;
}
#else
#define THREADS 3
#define SIGNALS 1000

extern int mrun_has_avx2(void); /* cpu-x86_64.c: memcpy uses AVX2 */

static void* (*volatile copy)(void*, const void*, size_t) = memcpy;
static volatile int signals, bad_copies;
static char from[300];

static void on_alarm(int sig) {
  char to[sizeof from]; /* two threads can run the handler at the same time */

  (void)sig;
  memset(to, 0, sizeof to);
  copy(to, from, sizeof from);
  for (size_t i = 0; i < sizeof from; i++)
    bad_copies += to[i] != from[i];
  signals++;
}

#define EACH(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14)
#define LOAD(n) "vmovdqu 32*" #n "(%[p]), %%ymm" #n "\n\t"
#define COMPARE(n)                                 \
  "vpcmpeqb 32*" #n "(%[p]), %%ymm" #n ", %%ymm15\n\t" \
  "vpmovmskb %%ymm15, %%eax\n\t"                   \
  "cmpl $-1, %%eax\n\t"                            \
  "jne 2f\n\t"

/* Returns 1 when a register differs from what was loaded into it, 0 after SIGNALS signals. */
static __attribute__((target("avx2"), noinline)) int hold(const unsigned char* p) {
  int lost;

  __asm__ volatile(EACH(LOAD) "1:\n\t" EACH(COMPARE) "cmpl %[want], %[signals]\n\t"
                   "jl 1b\n\t"
                   "xorl %[lost], %[lost]\n\t"
                   "jmp 3f\n\t"
                   "2: movl $1, %[lost]\n\t"
                   "3: vzeroupper"
                   : [lost] "=r"(lost)
                   : [p] "r"(p), [signals] "m"(signals), [want] "i"(SIGNALS)
                   : "eax", "cc", "memory", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "xmm8",
                     "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15");
  return lost;
}

static void* run(void* arg) {
  unsigned char pattern[15 * 32];

  for (size_t i = 0; i < sizeof pattern; i++)
    pattern[i] = (unsigned char)(1 + i * 7 + (size_t)arg * 83);
  return (void*)(long)hold(pattern);
}

int main(void) {
  if (!mrun_has_avx2()) {
    puts("limit: no AVX2");
    return getenv("HOST_AVX2") ? 1 : 0;
  }
  for (size_t i = 0; i < sizeof from; i++)
    from[i] = (char)(i * 3 + 1);
  if (signal(SIGALRM, on_alarm) == SIG_ERR)
    return 2;

  pthread_t t[THREADS];

  for (size_t i = 0; i < THREADS; i++)
    if (pthread_create(&t[i], 0, run, (void*)i))
      return 3;

  /* The signals go to the threads with the registers, not to this one. */
  sigset_t alarm_only;
  struct itimerval every = {{0, 500}, {0, 500}}, off = {{0, 0}, {0, 0}};
  int lost = 0;

  sigemptyset(&alarm_only);
  sigaddset(&alarm_only, SIGALRM);
  if (pthread_sigmask(SIG_BLOCK, &alarm_only, 0) || setitimer(ITIMER_REAL, &every, 0))
    return 4;
  for (int i = 0; i < THREADS; i++) {
    void* r;

    if (pthread_join(t[i], &r))
      return 5;
    lost += r != 0;
  }
  setitimer(ITIMER_REAL, &off, 0);
  printf("%d signals, %d threads lost a register, %d wrong bytes\n", signals, lost, bad_copies);
  return lost || bad_copies ? 6 : 0;
}
#endif
