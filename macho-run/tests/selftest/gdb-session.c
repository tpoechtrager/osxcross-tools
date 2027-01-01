// The program of tests/gdb-session.py, which debugs it through the stub of --gdb. The functions are the places where
// the session stops it.
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>

char text[] = "abcdefghijklmno";
volatile int watched, handled, owned, faulted, go, result;
static sigjmp_buf back;
static int fds[2];

#define PLACE __attribute__((noinline))

PLACE void started(void) { __asm__ volatile(""); }
PLACE void store(void) { watched = 1; }
PLACE void load(void) {
  // Into the register of the address.
  unsigned long p = (unsigned long)&watched;
#ifdef __aarch64__
  __asm__ volatile("ldr %w0, [%0]" : "+r"(p));
#elif defined(__arm__)
  __asm__ volatile("ldr %0, [%0]" : "+r"(p));
#else
  __asm__ volatile("mov (%0), %k0" : "+r"(p));
#endif
}
PLACE void watched_done(void) { __asm__ volatile(""); }
PLACE void stepped(void) {
  for (int i = 0; i < 4; i++)
    result++;
}
PLACE void handler(int sig) { handled++; }
PLACE void returned(void) { __asm__ volatile(""); }
PLACE void raise_signal(void) {
  raise(SIGUSR1);
  result++;
  __asm__ volatile(".globl _raise_signal_end\n_raise_signal_end:");
  returned();
}

// The signal that it raises itself is blocked until it returns.
PLACE void own_handler(int sig) {
  if (++owned == 1)
    raise(SIGUSR2);
}
PLACE void raise_own(void) {
  raise(SIGUSR2);
  __asm__ volatile("nop\n.globl _raise_own_end\n_raise_own_end:");
  returned();
}

PLACE void fault_handler(int sig) {
  faulted++;
  siglongjmp(back, 1);
}
PLACE void bad_load(void) {
  if (!sigsetjmp(back, 1))
    (void)*(volatile int *)8;
}

#if defined(__arm__) && defined(__thumb__)
volatile int it_stored;

// Adds 1: the instructions behind the IT block run after a watchpoint stop at the store inside it.
PLACE void it_block(void) {
  int v = 0;
  __asm__ volatile("cmp %1, #1\n"
                   "it eq\n"
                   "streq %1, [%2]\n"
                   "cmp %1, #2\n"
                   "b 1f\n"
                   "1:\n"
                   "add %0, %0, #1\n"
                   : "+r"(v)
                   : "r"(1), "r"(&it_stored)
                   : "cc", "memory");
  result += v;
}
#else
PLACE void it_block(void) { result++; }
#endif

static void *worker(void *arg) {
  char c;
  read(fds[0], &c, 1);
  return arg;
}

int main(void) {
  alarm(600); // above the limit of the session
  pthread_t t;
  if (pipe(fds) || pthread_create(&t, 0, worker, 0))
    return 2;
  usleep(10000); // the worker waits in read
  signal(SIGUSR1, handler);
  signal(SIGUSR2, own_handler);
  signal(SIGSEGV, fault_handler);
  started();
  store();
  load(); // one for a read, one for an access watchpoint
  load();
  watched_done();
  stepped();
  raise_signal();
  raise_own();
  bad_load();
  it_block();
  while (!go)
    ;
  write(fds[1], "x", 1);
  pthread_join(t, 0);
  printf("gdb-session: result=%d handled=%d\n", result, handled);
  return 0;
}
