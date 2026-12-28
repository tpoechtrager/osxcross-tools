/* Interrupt a thread with all 32 ZMM registers and all eight masks live. The handlers overwrite every register. */
#include <mach/mach.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <unistd.h>

extern unsigned mrun_avx2_state;
extern int mrun_has_avx2(void);

#define MASKS(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7)
#define VECTORS(X)                                                                                 \
  MASKS(X) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15) X(16) X(17) X(18) X(19) X(20) X(21) \
  X(22) X(23) X(24) X(25) X(26) X(27) X(28) X(29) X(30) X(31)
#define LOAD_Z(n) "vmovdqu64 64*" #n "(%[in]), %%zmm" #n "\n\t"
#define LOAD_K(n) "kmovq 2048+8*" #n "(%[in]), %%k" #n "\n\t"
#define SAVE_Z(n) "vmovdqu64 %%zmm" #n ", 64*" #n "(%[out])\n\t"
#define SAVE_K(n) "kmovq %%k" #n ", 2048+8*" #n "(%[out])\n\t"
#define Z(n) , "zmm" #n
#define K(n) , "k" #n
#define AVX512 __attribute__((target("avx512f,avx512bw,avx512vl"), noinline))

static unsigned char pattern[32 * 64 + 8 * 8], other[sizeof pattern], result[sizeof pattern];
static int ready, done, alarms, directed;

static AVX512 void interrupt(int sig) {
  __asm__ volatile(VECTORS(LOAD_Z) MASKS(LOAD_K) : : [in] "r"(other) : "memory" VECTORS(Z) MASKS(K));
  __atomic_add_fetch(sig == SIGALRM ? &alarms : &directed, 1, __ATOMIC_RELAXED);
}

static AVX512 void* hold(void* arg) {
  (void)arg;
  __asm__ volatile(VECTORS(LOAD_Z) MASKS(LOAD_K)
                   "movl $1, %[ready]\n\t"
                   "1: pause\n\t"
                   "cmpl $0, %[done]\n\t"
                   "je 1b\n\t"
                   VECTORS(SAVE_Z) MASKS(SAVE_K)
                   : [ready] "=m"(ready)
                   : [in] "r"(pattern), [out] "r"(result), [done] "m"(done)
                   : "memory", "cc" VECTORS(Z) MASKS(K));
  return 0;
}

int main(void) {
  if (!mrun_has_avx2() || mrun_avx2_state < 3) {
    puts("limit: no AVX-512F/BW/VL");
    return getenv("HOST_AVX512") ? 1 : 0;
  }
  for (size_t i = 0; i < sizeof pattern; i++) {
    pattern[i] = (unsigned char)(1 + i * 7 + i / 64);
    other[i] = ~pattern[i];
  }
  if (signal(SIGALRM, interrupt) == SIG_ERR || signal(SIGUSR1, interrupt) == SIG_ERR)
    return 2;

  pthread_t t;
  if (pthread_create(&t, 0, hold, 0))
    return 3;
  while (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE))
    usleep(100);

  /* Only the worker should receive the timer signals. */
  sigset_t mask;
  struct itimerval every = {{0, 1000}, {0, 1000}}, off = {{0, 0}, {0, 0}};
  sigemptyset(&mask);
  sigaddset(&mask, SIGALRM);
  if (pthread_sigmask(SIG_BLOCK, &mask, 0) || setitimer(ITIMER_REAL, &every, 0))
    return 4;
  while (__atomic_load_n(&alarms, __ATOMIC_RELAXED) < 500)
    usleep(1000);
  if (setitimer(ITIMER_REAL, &off, 0))
    return 5;

  mach_port_t port = pthread_mach_thread_np(t);
  for (int i = 0; i < 100; i++) {
    if (thread_suspend(port) || thread_resume(port) || pthread_kill(t, SIGUSR1))
      return 6;
    while (__atomic_load_n(&directed, __ATOMIC_RELAXED) <= i)
      usleep(100);
  }
  __atomic_store_n(&done, 1, __ATOMIC_RELEASE);
  if (pthread_join(t, 0))
    return 7;
  printf("%d timer signals, %d directed signals, 100 suspend/resume pairs\n", alarms, directed);
  for (size_t i = 0; i < sizeof pattern; i++)
    if (pattern[i] != result[i]) {
      printf("%s%zu byte %zu changed\n", i < 2048 ? "zmm" : "k", i < 2048 ? i / 64 : (i - 2048) / 8,
             i < 2048 ? i % 64 : i % 8);
      return 8;
    }
  return 0;
}
