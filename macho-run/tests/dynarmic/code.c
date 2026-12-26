// Threads that run code while other threads change it, take its memory away or fork. Prints what is wrong and exits
// with 1. Usage: code [milliseconds [green | functions]]. "green" leaves out the tests in which one green thread would
// run for ever, because it is nearly always in the C library. With a number, the new code goes on until there are at
// least that many functions, however long that takes.
#include <libkern/OSCacheControl.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { Page = 16384, Threads = 6 };
typedef uint32_t (*Function)(void);

static uint64_t limit = 1000;
static long leastFunctions;
static atomic_int over;
static atomic_long failures, calls;

static uint64_t now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

static void wrong(const char* what, uint64_t a, uint64_t b) {
  if (atomic_fetch_add(&failures, 1) < 10) {
    printf("%s: %llu, not %llu\n", what, (unsigned long long)a, (unsigned long long)b);
  }
}

// A test that has done nothing has not tested anything.
static void progress(const char* what, long n) {
  if (!n) {
    wrong(what, 0, 1);
  }
}

static void start(pthread_t* t, int n, void* (*fn)(void*)) {
  atomic_store(&over, 0);
  for (int i = 0; i < n; i++) {
    if (pthread_create(&t[i], NULL, fn, (void*)(intptr_t)i)) {
      wrong("pthread_create", 1, 0);
      exit(1);
    }
  }
}

static void join(pthread_t* t, int n) {
  atomic_store(&over, 1);
  for (int i = 0; i < n; i++) {
    pthread_join(t[i], NULL);
  }
}

static void writeFunction(uint32_t* p, uint32_t value) {
  p[0] = 0x52800000 | (value & 0xffff) << 5; // mov w0, #low
  p[1] = 0x72a00000 | value >> 16 << 5;      // movk w0, #high, lsl #16
  p[2] = 0xd65f03c0;                         // ret
}

// ---- A function that one thread writes again and again ----

static uint32_t* changing;
static _Atomic uint32_t version;

static void* callChanging(void* arg) {
  (void)arg;
  while (!atomic_load(&over)) {
    const uint32_t least = atomic_load_explicit(&version, memory_order_acquire);
    __asm__ volatile("isb");
    const uint32_t v = ((Function)(void*)changing)();

    // A smaller number than in the last call is no failure: until the writer has invalidated the cache, a thread may see
    // the new instruction and then the old one again.
    if (v < least) {
      wrong("old code", v, least);
    }
    atomic_fetch_add_explicit(&calls, 1, memory_order_relaxed);
  }
  return NULL;
}

static void changedCode(void) {
  pthread_t t[Threads];
  const uint64_t end = now() + limit;
  uint32_t n = 0;

  // A single instruction changes, as a CPU can do it while others run it.
  changing = mmap(NULL, Page, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANON | MAP_PRIVATE | MAP_JIT, -1, 0);
  writeFunction(changing, 0);
  changing[1] = 0xd503201f; // nop
  sys_icache_invalidate(changing, 12);
  start(t, Threads, callChanging);
  while (now() < end && n < 0xffff) {
    n++;
    __atomic_store_n(&changing[0], 0x52800000 | n << 5, __ATOMIC_RELAXED);
    if (n % 2) {
      sys_icache_invalidate(changing, 4);
    } else {
      __asm__ volatile("dc cvau, %0\n dsb ish\n ic ivau, %0\n dsb ish\n isb" : : "r"(changing) : "memory");
    }
    atomic_store_explicit(&version, n, memory_order_release);
    for (volatile int i = 0; i < 2000; i++) {
    }
  }
  join(t, Threads);
  const long done = atomic_exchange(&calls, 0);
  progress("changed code: versions", n);
  progress("changed code: calls", done);
  printf("changed code: %u versions, %ld calls\n", n, done);
}

// ---- A barrier next to a pair changes ----

// ldp and stp with a barrier are one access of 16 bytes, also after the barrier has gone or come back. The barrier is on
// another page than the pair (dynarmic drops translations by pages of 4 KB), and only the barrier is invalidated.
static void changedBarrier(void) {
  static uint64_t data[2] __attribute__((aligned(16)));
  const uint32_t Nop = 0xd503201f, DmbIsh = 0xd5033bbf, DmbIshld = 0xd50339bf;
  uint32_t* p = mmap(NULL, Page, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANON | MAP_PRIVATE | MAP_JIT, -1, 0);
  uint32_t* const ldp = p + 1023; // the last word of a page
  uint32_t* const dmbBefore = p + 2047;
  uint64_t (*load)(uint64_t*) = (uint64_t (*)(uint64_t*))(void*)ldp;
  void (*store)(uint64_t*, uint64_t, uint64_t) = (void (*)(uint64_t*, uint64_t, uint64_t))(void*)(dmbBefore + 1);

  ldp[0] = 0xa9400801; // ldp x1, x2, [x0]
  ldp[1] = DmbIshld;
  ldp[2] = 0x8b020020; // add x0, x1, x2
  ldp[3] = 0xd65f03c0; // ret
  dmbBefore[0] = DmbIsh;
  dmbBefore[1] = 0xa9000801; // stp x1, x2, [x0]
  dmbBefore[2] = 0xd65f03c0; // ret
  sys_icache_invalidate(p, Page);

  for (int round = 0; round < 4; round++) {
    for (uint64_t i = 0; i < 100; i++) {
      store(data, i, 3 * i);
      const uint64_t v = load(data);
      if (v != 4 * i) {
        wrong("pair", v, 4 * i);
      }
    }
    ldp[1] = round % 2 ? DmbIshld : Nop;
    dmbBefore[0] = round % 2 ? DmbIsh : Nop;
    sys_icache_invalidate(&ldp[1], 4);
    sys_icache_invalidate(&dmbBefore[0], 4);
  }
  munmap(p, Page);
  printf("changed barrier: done\n");
}

// ---- New code all the time, in every thread, more than the loader keeps ----

static void* makeCode(void* arg) {
  const uint32_t me = (uint32_t)(intptr_t)arg + 1;
  uint32_t* p = mmap(NULL, 16 * Page, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANON | MAP_PRIVATE | MAP_JIT, -1, 0);
  const uint32_t size = 16 * Page / 4;

  for (uint32_t n = 0; !atomic_load(&over); n++) {
    uint32_t i, expected = 0;

    p[0] = 0x52800000; // mov w0, #0
    for (i = 1; i + 3 < size / 4; i += 2) {
      const uint32_t add = (n * me + i) & 0xfff;
      p[i] = 0x11000000 | add << 10; // add w0, w0, #add
      p[i + 1] = i % 64 == 1 ? 0x14000001 : 0xd503201f; // b to the next instruction, nop
      expected += add;
    }
    p[i] = 0xd65f03c0;
    sys_icache_invalidate(p, 4 * (i + 1));
    // More than 16 calls: the first ones of new code run in an interpreter.
    for (int k = 0; k < 20; k++) {
      const uint32_t v = ((Function)(void*)p)();
      if (v != expected) {
        wrong("new code", v, expected);
      }
    }
    atomic_fetch_add_explicit(&calls, 1, memory_order_relaxed);
  }
  munmap(p, 16 * Page);
  return NULL;
}

static void newCode(void) {
  pthread_t t[Threads];

  start(t, Threads, makeCode);
  usleep((useconds_t)limit * 1000);
  while (atomic_load(&calls) < leastFunctions) {
    usleep(10000);
  }
  join(t, Threads);
  const long done = atomic_exchange(&calls, 0);
  progress("new code: functions", done);
  printf("new code: %ld functions\n", done);
}

// ---- Memory and code that come and go ----

static _Thread_local sigjmp_buf back;
static _Thread_local volatile int guarded;
static char* area; // 8 pages
static atomic_long faults;

static void onFault(int sig, siginfo_t* info, void* context) {
  (void)context;
  if (!guarded) {
    signal(sig, SIG_DFL);
    return;
  }
  if ((char*)info->si_addr < area || (char*)info->si_addr >= area + 8 * Page) {
    wrong("address of a fault", (uint64_t)info->si_addr, (uint64_t)area);
  }
  siglongjmp(back, 1);
}

static void* useArea(void* arg) {
  volatile unsigned i = (unsigned)(intptr_t)arg;

  while (!atomic_load(&over)) {
    char* page = area + i++ % 4 * 2 * Page;

    if (sigsetjmp(back, 1)) {
      guarded = 0;
      atomic_fetch_add_explicit(&faults, 1, memory_order_relaxed);
      continue;
    }
    guarded = 1;
    switch (i % 5) {
      case 0: { // data: zero, or what a thread has written
        const uint64_t v = *(volatile uint64_t*)(page + Page + 8 * (i % 64));
        if (v && v != 0x1122334455667788) {
          wrong("data", v, 0x1122334455667788);
        }
        break;
      }
      case 1: *(volatile uint64_t*)(page + Page + 8 * (i % 64)) = 0x1122334455667788; break;
      case 2: atomic_compare_exchange_strong((_Atomic uint64_t*)(void*)(page + Page + 1024), &(uint64_t){0}, 5); break;
      default: {
        const uint32_t v = ((Function)(void*)page)();
        if (v != 7) {
          wrong("code that comes and goes", v, 7);
        }
      }
    }
    guarded = 0;
    atomic_fetch_add_explicit(&calls, 1, memory_order_relaxed);
  }
  return NULL;
}

static void makePages(char* page) { // one with code and one with data
  if (mmap(page, 2 * Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | MAP_FIXED, -1, 0) != page) {
    wrong("mmap", 0, 1);
  }
  writeFunction((uint32_t*)(void*)page, 7);
  sys_icache_invalidate(page, 12);
  mprotect(page, Page, PROT_READ | PROT_EXEC);
}

static void mappedMemory(void) {
  pthread_t t[Threads];
  const uint64_t end = now() + limit;
  long n = 0;
  struct sigaction sa;
  int i;

  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = onFault;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, NULL);
  sigaction(SIGBUS, &sa, NULL);
  sigaction(SIGILL, &sa, NULL); // a page that is written and not executable yet

  area = mmap(NULL, 8 * Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
  for (i = 0; i < 4; i++) {
    makePages(area + 2 * i * Page);
  }
  start(t, Threads, useArea);
  while (now() < end) {
    char* page = area + n % 4 * 2 * Page;

    switch (n++ / 4 % 4) {
      case 0: mprotect(page, 2 * Page, PROT_NONE); break;
      case 1: mprotect(page, Page, PROT_READ | PROT_EXEC); mprotect(page + Page, Page, PROT_READ); break;
      case 2: mmap(page, 2 * Page, PROT_NONE, MAP_ANON | MAP_PRIVATE | MAP_FIXED, -1, 0); break;
      case 3: makePages(page); break;
    }
  }
  join(t, Threads);
  const long done = atomic_exchange(&calls, 0);
  progress("mapped memory: changes", n);
  progress("mapped memory: accesses", done);
  progress("mapped memory: faults", atomic_load(&faults));
  printf("mapped memory: %ld changes, %ld accesses, %ld faults\n", n, done, atomic_load(&faults));
  signal(SIGSEGV, SIG_DFL), signal(SIGBUS, SIG_DFL), signal(SIGILL, SIG_DFL);
}

// ---- fork while threads translate, and while they start and end ----

static void* shortThread(void* arg) {
  return (void*)((intptr_t)arg + 1);
}

static atomic_long threadsEnded;

static void* startThreads(void* arg) {
  (void)arg;
  while (!atomic_load(&over)) {
    pthread_t t;
    void* v;
    if (pthread_create(&t, NULL, shortThread, (void*)41) == 0) {
      pthread_join(t, &v);
      if ((intptr_t)v != 42) {
        wrong("result of a thread", (uint64_t)(intptr_t)v, 42);
      }
      atomic_fetch_add_explicit(&threadsEnded, 1, memory_order_relaxed);
    }
  }
  return NULL;
}

static void* mixed(void* arg) {
  return ((intptr_t)arg % 2 ? makeCode : startThreads)(arg);
}

static void forks(void) {
  pthread_t t[Threads];
  const uint64_t end = now() + limit;
  long n = 0;

  start(t, Threads, mixed);
  while (now() < end) {
    const pid_t pid = fork();
    int status = 0;

    if (!pid) { // new code and new threads work in the child
      pthread_t other;
      void* v = NULL;
      uint32_t* p = mmap(NULL, Page, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANON | MAP_PRIVATE | MAP_JIT, -1, 0);
      writeFunction(p, 1000000 + (uint32_t)n);
      sys_icache_invalidate(p, 12);
      const int ok = ((Function)(void*)p)() == 1000000 + (uint32_t)n &&
                     !pthread_create(&other, NULL, shortThread, (void*)41) && !pthread_join(other, &v) && (intptr_t)v == 42;
      _exit(ok ? 0 : 1);
    }
    if (pid < 0 || waitpid(pid, &status, 0) != pid || status) {
      wrong("child", (uint64_t)status, 0);
    }
    n++;
  }
  join(t, Threads);
  const long made = atomic_exchange(&calls, 0), ended = atomic_load(&threadsEnded);
  progress("forks: forks", n);
  progress("forks: functions", made);
  progress("forks: threads", ended);
  printf("forks: %ld, with %ld functions and %ld threads\n", n, made, ended);
}

int main(int argc, char** argv) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (argc > 1) {
    limit = strtoull(argv[1], NULL, 10);
  }
  const int green = argc > 2 && !strcmp(argv[2], "green");
  if (argc > 2 && !green) {
    leastFunctions = strtol(argv[2], NULL, 10);
  }

  changedCode();
  changedBarrier();
  newCode();
  if (!green) {
    mappedMemory();
    forks();
  }
  return atomic_load(&failures) != 0;
}
