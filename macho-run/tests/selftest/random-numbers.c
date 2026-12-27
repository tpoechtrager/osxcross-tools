// arc4random and arc4random_buf, a generator in the C library: the block function, no equal numbers in parent and child
// or in two threads, used numbers erased, a new seed after 1 MB. Also arc4random_uniform and getentropy.
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      fprintf(stderr, "random-numbers: line %d: %s\n", __LINE__, #cond);   \
      _exit(1);                                                            \
    }                                                                      \
  } while (0)

extern void mrun_chacha20_block(const uint32_t state[16], uint32_t out[16]);

typedef struct {
  uint64_t a, b;
} number;

static void block_function(void) {
  // RFC 8439, 2.3.2
  uint32_t state[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0x09000000, 0x4a000000};
  static const unsigned char want[64] = {
      0x10, 0xf1, 0xe7, 0xe4, 0xd1, 0x3b, 0x59, 0x15, 0x50, 0x0f, 0xdd, 0x1f, 0xa3, 0x20, 0x71, 0xc4,
      0xc7, 0xd1, 0xf4, 0xc7, 0x33, 0xc0, 0x68, 0x03, 0x04, 0x22, 0xaa, 0x9a, 0xc3, 0xd4, 0x6c, 0x4e,
      0xd2, 0x82, 0x64, 0x46, 0x07, 0x9f, 0xaa, 0x09, 0x14, 0xc2, 0xd7, 0x05, 0xd9, 0x8b, 0x02, 0xa2,
      0xb5, 0x12, 0x9c, 0xd1, 0xde, 0x16, 0x4e, 0xb9, 0xcb, 0xd0, 0x83, 0xe8, 0xa2, 0x50, 0x3c, 0x4e};
  uint32_t out[16];

  for (int i = 0; i < 32; i++)
    ((unsigned char*)&state[4])[i] = (unsigned char)i;
  mrun_chacha20_block(state, out);
  CHECK(!memcmp(out, want, sizeof want));
}

static int compare(const void* a, const void* b) {
  return memcmp(a, b, sizeof(number));
}

static void all_differ(number* n, size_t count) {
  qsort(n, count, sizeof *n, compare);
  for (size_t i = 1; i < count; i++)
    CHECK(memcmp(&n[i - 1], &n[i], sizeof *n));
}

#define PER_THREAD 5000
#define THREADS 80 // more than there are generators
static number numbers[THREADS * PER_THREAD];

static int start;
static void* draw(void* to) {
  while (!__atomic_load_n(&start, __ATOMIC_SEQ_CST))
    sched_yield();
  for (int i = 0; i < PER_THREAD; i++)
    arc4random_buf((number*)to + i, sizeof(number));
  return NULL;
}

static void sizes(void) {
  static unsigned char big[300000];

  for (size_t n = 0; n < 2000; n = n * 5 / 4 + 1) {
    memset(big, 0xaa, n + 1);
    arc4random_buf(big, n);
    CHECK(big[n] == 0xaa);
  }

  // Every byte value about equally often.
  int count[256] = {0};
  arc4random_buf(big, sizeof big);
  for (size_t i = 0; i < sizeof big; i++)
    count[big[i]]++;
  for (int i = 0; i < 256; i++)
    CHECK(count[i] > 850 && count[i] < 1500);

  uint32_t all = 0, any = ~0u;
  for (int i = 0; i < 100; i++) {
    uint32_t r = arc4random();
    all |= r;
    any &= r;
  }
  CHECK(all == ~0u && any == 0);

  int seen[7] = {0};
  for (int i = 0; i < 1000; i++) {
    uint32_t r = arc4random_uniform(7);
    CHECK(r < 7);
    seen[r]++;
  }
  for (int i = 0; i < 7; i++)
    CHECK(seen[i] > 60);
  CHECK(arc4random_uniform(0) == 0 && arc4random_uniform(1) == 0);
}

static void entropy(void) {
  unsigned char a[257], b[256];

  memset(a, 0, sizeof a);
  memset(b, 0, sizeof b);
  CHECK(getentropy(a, 256) == 0 && a[256] == 0 && getentropy(b, 256) == 0 && memcmp(a, b, 256));
  CHECK(getentropy(a, 0) == 0);
  errno = 0;
  CHECK(getentropy(a, 257) == -1 && errno == EIO);
  errno = 0;
  CHECK(getentropy((void*)8, 16) == -1 && errno == EFAULT);
}

// The next numbers of the calling process, and those of a child that fork has made with PID.
static void differ_from(pid_t pid, const int p[2]) {
  static number here[200], there[200];
  int st;

  arc4random_buf(here, sizeof here);
  if (pid == 0)
    _exit(write(p[1], here, sizeof here) != sizeof here);

  CHECK(pid > 0 && read(p[0], there, sizeof there) == sizeof there);
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  number both[400];
  memcpy(both, here, sizeof here);
  memcpy(both + 200, there, sizeof there);
  all_differ(both, 400);
}

// A fault while arc4random_buf writes a number: the handler makes the page writable and calls fork.
// Only once: a handler that forks for a fault it does not remove would do so without end, in each child too.
#define PAGE 65536
static char* page;
static volatile pid_t forked;
static void fork_now(int sig, siginfo_t* info, void* context) {
  (void)context;
  signal(sig, SIG_DFL);
  if ((char*)info->si_addr < page || (char*)info->si_addr >= page + PAGE || mprotect(page, PAGE, PROT_READ | PROT_WRITE) != 0)
    _exit(1);
  forked = fork();
}

static void processes(void) {
  int p[2], st;
  number n, m;

  CHECK(pipe(p) == 0);
  for (int i = 0; i < 20; i++) {
    arc4random_buf(&n, sizeof n);
    differ_from(fork(), p);
  }

  // A child of vfork uses the generators in the memory of the parent.
  static number other;
  pid_t pid = vfork();
  if (pid == 0) {
    arc4random_buf(&other, sizeof other);
    _exit(write(p[1], &other, sizeof other) != sizeof other);
  }
  arc4random_buf(&n, sizeof n);
  CHECK(read(p[0], &m, sizeof m) == sizeof m && memcmp(&n, &m, sizeof n));
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);

  page = mmap(NULL, PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
  CHECK(page != MAP_FAILED);
  struct sigaction act;
  memset(&act, 0, sizeof act);
  act.sa_sigaction = fork_now;
  act.sa_flags = SA_SIGINFO;
  for (int i = 0; i < 5; i++) {
    CHECK(sigaction(SIGSEGV, &act, NULL) == 0 && sigaction(SIGBUS, &act, NULL) == 0);
    CHECK(mprotect(page, PAGE, PROT_NONE) == 0);
    arc4random_buf(page, sizeof n);
    if (forked == 0)
      _exit(write(p[1], page, sizeof n) != sizeof n);
    CHECK(read(p[0], &m, sizeof m) == sizeof m && memcmp(page, &m, sizeof m));
    CHECK(waitpid(forked, &st, 0) == forked && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  }
  signal(SIGSEGV, SIG_DFL);
  signal(SIGBUS, SIG_DFL);
  close(p[0]);
  close(p[1]);
}

// A number that arc4random_buf has given out is nowhere in the data of the program any more.
static void erased(void) {
  extern char data_start[] __asm("segment$start$__DATA");
  extern char data_end[] __asm("segment$end$__DATA");
  uint64_t r[2];

  for (int i = 0; i < 20; i++) {
    arc4random_buf(r, sizeof r);
    for (char* p = data_start; p + sizeof(uint64_t) <= data_end; p += 4) {
      uint64_t v;

      memcpy(&v, p, sizeof v);
      CHECK(v != r[0] && v != r[1]);
    }
  }
}

int main(void) {
  block_function();
  erased(); // first: all numbers so far had 16 bytes, so they are aligned
  sizes();
  entropy();
  processes();

  pthread_t t[THREADS];
  for (int i = 0; i < THREADS; i++)
    CHECK(pthread_create(&t[i], NULL, draw, &numbers[i * PER_THREAD]) == 0);
  __atomic_store_n(&start, 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < THREADS; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  all_differ(numbers, THREADS * PER_THREAD);
  puts("random-numbers: ok");
  return 0;
}
