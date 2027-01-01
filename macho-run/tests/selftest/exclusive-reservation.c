// The reservation of an exclusive load of arm64 ends where a store exclusive of another thread, a signal handler or a
// different address comes in: the store then fails. Aligned and, with UNALIGNED=1, unaligned inside 16 bytes, which the
// native helper and dynarmic emulate (macOS and Unicorn fault). FOREIGN=0 leaves out the store to another address,
// after which dynarmic with real threads keeps the reservation. Other architectures have no such test.
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if defined(__aarch64__)
static uint64_t load(uint64_t *p) {
  uint64_t v;
  __asm__ volatile("ldxr %0, [%1]" : "=&r"(v) : "r"(p) : "memory");
  return v;
}

// 0: stored
static unsigned store(uint64_t *p, uint64_t v) {
  unsigned failed;
  __asm__ volatile("stxr %w0, %1, [%2]" : "=&r"(failed) : "r"(v), "r"(p) : "memory");
  return failed;
}

static _Alignas(16) char buffer[64];
static uint64_t *word, *other;
static unsigned result;

static void *loader_thread(void *arg) {
  load(word);
  return arg;
}

static void *storer_thread(void *arg) {
  result = store(word, 0x2222);
  return arg;
}

static void on_signal(int sig) {
  (void)sig;
  result = store(word, 0x3333);
}

static int fails;
static void check(const char *what, int offset, int ok) {
  if (!ok) {
    fprintf(stderr, "exclusive-reservation: %s, offset %d: result %u\n", what, offset, result);
    fails++;
  }
}

static void run(int offset) {
  pthread_t t;
  memset(buffer, 0, sizeof buffer);
  word = (uint64_t *)(buffer + offset);
  other = (uint64_t *)(buffer + 32 + offset);

  // The next thread takes the place of the one that has ended. The join returns before the helper has given that place
  // up, which nothing shows to the program.
  pthread_create(&t, 0, loader_thread, 0);
  pthread_join(t, 0);
  usleep(20000);
  result = 0;
  pthread_create(&t, 0, storer_thread, 0);
  pthread_join(t, 0);
  check("a new thread", offset, result == 1);

  result = 0;
  load(word);
  raise(SIGUSR1);
  check("in a signal handler", offset, result == 1);

  load(word);
  raise(SIGUSR2); // ignored by the handler below
  result = store(word, 0x4444);
  check("after a signal handler", offset, result == 1);

  if (!getenv("FOREIGN") || atoi(getenv("FOREIGN"))) {
    load(word);
    store(other, 0x5555);
    result = store(word, 0x6666);
    check("after a store to another address", offset, result == 1);
  }

  int tries = 0;

  for (int i = 0; i < 1000; i++)
    while (tries++ < 100000 && store(word, load(word) + 1)) {
    }

  result = (unsigned)*word;
  check("a loop", offset, tries < 100000);
}

static void nothing(int sig) { (void)sig; }
#endif

int main(void) {
#if defined(__aarch64__)
  signal(SIGUSR1, on_signal);
  signal(SIGUSR2, nothing);
  run(0);

  if (getenv("UNALIGNED") && atoi(getenv("UNALIGNED")))
    run(4);

  if (fails)
    return 1;
#endif
  puts("exclusive-reservation: ok");
  return 0;
}
