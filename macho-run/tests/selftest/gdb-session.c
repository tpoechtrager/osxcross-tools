// The program of tests/gdb-session.py, which debugs it through the stub of --gdb. The functions are the places where
// the session stops it.
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>

char text[] = "abcdefghijklmno";
volatile int watched, handled, go, result;
static int fds[2];

#define PLACE __attribute__((noinline))

PLACE void started(void) { __asm__ volatile(""); }
PLACE void store(void) { watched = 1; }
PLACE void load(void) {
#ifdef __aarch64__
  // Not into the register of the address: the stub stops such a load too early.
  __asm__ volatile("ldr w9, [%0]" ::"r"(&watched) : "w9");
#else
  (void)watched;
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

#if defined(__arm__) && defined(__thumb__)
// Adds 1: the block must go on behind a stop at its second instruction.
PLACE void it_block(void) {
  int v = 0;
  __asm__ volatile("cmp %1, #1\n"
                   "itte eq\n"
                   "addeq %0, #0\n"
                   ".globl _it_second\n"
                   "_it_second:\n"
                   "addeq %0, #1\n"
                   "addne %0, #100\n"
                   : "+r"(v)
                   : "r"(1)
                   : "cc");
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
  alarm(60);
  pthread_t t;
  if (pipe(fds) || pthread_create(&t, 0, worker, 0))
    return 2;
  usleep(10000); // the worker waits in read
  signal(SIGUSR1, handler);
  started();
  store();
  load(); // one for a read, one for an access watchpoint
  load();
  watched_done();
  stepped();
  raise_signal();
  it_block();
  while (!go)
    ;
  write(fds[1], "x", 1);
  pthread_join(t, 0);
  printf("gdb-session: result=%d handled=%d\n", result, handled);
  return 0;
}
