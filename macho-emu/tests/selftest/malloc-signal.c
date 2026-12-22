// A signal handler that allocates and frees while the interrupted threads do the same, at a high rate and on an
// alternate stack. malloc is not async-signal-safe on Darwin; here signals wait until the C library has returned or
// waits. A stress test: it does not show where the signals arrived. SIGNALS is their number.
#include <signal.h>
#include <sys/time.h>
#include "malloc-test.h"

int alt_stack(const stack_t*, stack_t*) __asm__("_sigaltstack"); // unavailable in the headers of watchOS

#define THREADS 3
#define LIVE 40

static long handled;
static int stop;

static void on_alarm(int s) {
  void* p[8];
  unsigned owner = 100;

  (void)s;
  for (size_t k = 0; k < 8; k++)
    p[k] = fill(alloc(8 + k * 16), 8 + k * 16, owner);
  for (size_t k = 0; k < 8; k++) {
    CHECK(intact(p[k], 8 + k * 16, owner));
    release(p[k]);
  }
  __atomic_add_fetch(&handled, 1, __ATOMIC_RELAXED);
}

static void* work(void* arg) {
  static char stacks[THREADS][64 * 1024];
  unsigned id = (unsigned)(uintptr_t)arg, x = id + 1;
  void* p[LIVE] = {0};
  size_t n[LIVE] = {0};
  stack_t st;

  memset(&st, 0, sizeof st);
  st.ss_sp = stacks[id];
  st.ss_size = sizeof stacks[id];
  CHECK(alt_stack(&st, NULL) == 0);
  while (!GET(stop)) {
    unsigned k = next_random(&x) % LIVE;

    if (p[k]) {
      CHECK(intact(p[k], n[k], id));
      release(p[k]);
    }
    n[k] = 1 + next_random(&x) % 150;
    p[k] = fill(alloc(n[k]), n[k], id);
  }
  for (int k = 0; k < LIVE; k++)
    release(p[k]);
  return NULL;
}

int main(void) {
  long signals = setting("SIGNALS", 300);
  struct itimerval every = {{0, 500}, {0, 500}}, off = {{0, 0}, {0, 0}};
  struct sigaction sa;
  pthread_t t[THREADS];

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_alarm;
  sa.sa_flags = SA_ONSTACK | SA_RESTART;
  CHECK(sigaction(SIGALRM, &sa, NULL) == 0);
  for (uintptr_t i = 1; i < THREADS; i++)
    CHECK(pthread_create(&t[i], NULL, work, (void*)i) == 0);
  CHECK(setitimer(ITIMER_REAL, &every, NULL) == 0);
  while (GET(handled) < signals)
    release(fill(alloc(48), 48, 90));
  CHECK(setitimer(ITIMER_REAL, &off, NULL) == 0);
  SET(stop, 1);
  for (int i = 1; i < THREADS; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  heap_statistics();
  puts("malloc-signal: ok");
  return 0;
}
