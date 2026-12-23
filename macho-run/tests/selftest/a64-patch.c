/* macho-run --native replaces instructions that the CPU lacks in the text of a program (native-runner/patch-aarch64.c).
   The program must not notice: threads that reach hundreds of them for the first time at once, signals, suspended
   threads, fork, a change of the protection of the text, and a stack without room. On a CPU that has the instructions
   this checks the program itself. ROUNDS=N sets the length. */
#include <libkern/OSCacheControl.h>
#include <mach/mach.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <sys/ucontext.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

extern char **environ;

/* Not declared for watchOS. */
extern kern_return_t suspend(mach_port_t thread) __asm__("_thread_suspend");
extern kern_return_t resume(mach_port_t thread) __asm__("_thread_resume");
extern kern_return_t get_state(mach_port_t thread, int flavor, thread_state_t state, mach_msg_type_number_t *count)
  __asm__("_thread_get_state");
extern kern_return_t set_state(mach_port_t thread, int flavor, thread_state_t state, mach_msg_type_number_t count)
  __asm__("_thread_set_state");

static int failed, rounds = 100000;

#define CHECK(cond)                                                      \
  do {                                                                   \
    if (!(cond)) {                                                       \
      printf("a64-patch: line %d: %s\n", __LINE__, #cond);               \
      __atomic_store_n(&failed, 1, __ATOMIC_SEQ_CST);                    \
    }                                                                    \
  } while (0)

/* uint64_t name(uint64_t words[2]): COUNT times an addition of 1 to words[0] and loads of words[1], which has to be 7,
   each with instructions of its own. Returns the number of other values. */
#define SITES(name, count)                                               \
  uint64_t name(uint64_t *words);                                        \
  __asm__(".text\n"                                                      \
          ".arch_extension lse\n"                                        \
          ".arch_extension rcpc\n"                                       \
          ".globl _" #name "\n"                                          \
          ".p2align 2\n"                                                 \
          "_" #name ":\n"                                                \
          "  mov x9, #1\n"                                               \
          "  mov x10, x0\n"                                              \
          "  add x12, x0, #8\n"                                          \
          "  mov x0, #0\n"                                               \
          ".rept " #count "\n"                                           \
          "  ldapr x14, [x12]\n"                                         \
          "  ldadd x9, x13, [x10]\n"                                     \
          "  cmp x14, #7\n"                                              \
          "  cinc x0, x0, ne\n"                                          \
          "  ldaprb w15, [x12]\n"                                        \
          "  ldaprh w16, [x12]\n"                                        \
          "  cmp x15, #7\n"                                              \
          "  ccmp x16, #7, #0, eq\n"                                     \
          "  cinc x0, x0, ne\n"                                          \
          ".endr\n"                                                      \
          "  ret\n")

/* There is a stub for each in the smallest area, which has room for 819. */
#define RACE_SITES 400
#define FORK_SITES 150
#define PROTECT_SITES 100
SITES(race_sites, 400);
SITES(fork_sites, 150);
SITES(protect_sites, 100);

/* uint64_t spin(uint64_t *word, uint64_t *stop): adds 1 to *word until *stop is set and returns how often. Fails with
   brk if a register or the flags change. */
uint64_t spin(uint64_t *word, uint64_t *stop);
extern const char spin_end[];
__asm__(".text\n"
        ".arch_extension lse\n"
        ".p2align 2\n"
        "_spin:\n"
        "  mov x2, #0\n"
        "  mov x9, #1\n"
        "  movz x10, #0x1010\n"
        "  movz x11, #0x1111\n"
        "  movz x12, #0x1212\n"
        "  movz x13, #0x1313\n"
        "  stp x10, x11, [sp, #-16]\n" /* the red zone */
        "  stp x12, x13, [sp, #-128]\n"
        "1:\n"
        "  cmp x9, #0\n" /* C */
        "  ldaddal x9, x3, [x0]\n"
        "  add x2, x2, #1\n"
        "  ldumaxb wzr, w3, [x1]\n"
        "  ldsminal xzr, x4, [x1]\n" /* *stop is 0 or 1 */
        "  b.ls 2f\n"
        "  cmp x9, #1\n"
        "  ccmp x10, x10, #0, eq\n"
        "  movz x5, #0x1010\n"
        "  ccmp x10, x5, #0, eq\n"
        "  movz x5, #0x1111\n"
        "  ccmp x11, x5, #0, eq\n"
        "  movz x5, #0x1212\n"
        "  ccmp x12, x5, #0, eq\n"
        "  movz x5, #0x1313\n"
        "  ccmp x13, x5, #0, eq\n"
        "  ldp x5, x6, [sp, #-16]\n"
        "  ccmp x5, x10, #0, eq\n"
        "  ccmp x6, x11, #0, eq\n"
        "  ldp x5, x6, [sp, #-128]\n"
        "  ccmp x5, x12, #0, eq\n"
        "  ccmp x6, x13, #0, eq\n"
        "  b.ne 2f\n"
        "  ldr x3, [x1, #8]\n"
        "  cbz x3, 1b\n"
        "  mov x0, x2\n"
        "  ret\n"
        "2:\n"
        "  brk #7\n"
        "_spin_end:\n");

/* Hundreds of instructions that no thread has executed before. */

static uint64_t start, words[2] = { 0, 7 };

static void *race(void *arg)
{
  (void) arg;
  while (!__atomic_load_n(&start, __ATOMIC_ACQUIRE))
    ;
  CHECK(race_sites(words) == 0);
  CHECK(race_sites(words) == 0);
  return 0;
}

static void test_race(void)
{
  pthread_t t[8];

  for (int i = 0; i < 8; i++)
    CHECK(pthread_create(&t[i], 0, race, 0) == 0);
  __atomic_store_n(&start, 1, __ATOMIC_RELEASE);
  for (int i = 0; i < 8; i++)
    pthread_join(t[i], 0);
  CHECK(words[0] == 8 * 2 * RACE_SITES);
}

/* Threads in spin() are interrupted, suspended and read. The pc is always in the text of the program. */

#define SPINNERS 4
extern const char text_start __asm__("segment$start$__TEXT"), text_end __asm__("segment$end$__TEXT");
static uint64_t spun, stop[2], handled, elsewhere;
static __thread int spinning;

static void *spinner(void *arg)
{
  volatile int *mine = &spinning; /* its address can come from a function of a dylib */
  uint64_t n;

  *mine = 1;
  n = spin(&spun, stop);
  *mine = 0;
  __atomic_add_fetch((uint64_t *) arg, n, __ATOMIC_SEQ_CST);
  return 0;
}

static void look(int sig, siginfo_t *si, void *context)
{
  const uint64_t pc = ((ucontext_t *) context)->uc_mcontext->__ss.__pc;

  (void) sig, (void) si;
  if (spinning && !(pc >= (uint64_t) &text_start && pc < (uint64_t) &text_end))
    __atomic_add_fetch(&elsewhere, 1, __ATOMIC_SEQ_CST);
  __atomic_add_fetch(&handled, 1, __ATOMIC_SEQ_CST);
}

static void test_signals(int n)
{
  static const int signals[] = { SIGUSR1, SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGALRM };
  const struct itimerval timer = { { 0, 1000 }, { 0, 1000 } }, off = { { 0, 0 }, { 0, 0 } };
  struct sigaction sa;
  pthread_t t[SPINNERS];
  uint64_t counted = 0;

  spun = stop[0] = stop[1] = 0;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = look;
  sa.sa_flags = SA_SIGINFO | SA_RESTART;
  sigfillset(&sa.sa_mask); /* look() itself calls functions of dylibs */
  for (unsigned i = 0; i < sizeof signals / sizeof signals[0]; i++)
    CHECK(sigaction(signals[i], &sa, 0) == 0);
  for (int i = 0; i < SPINNERS; i++)
    CHECK(pthread_create(&t[i], 0, spinner, &counted) == 0);
  setitimer(ITIMER_REAL, &timer, 0);

  for (int i = 0; i < n; i++) {
    const uint64_t before = __atomic_load_n(&handled, __ATOMIC_SEQ_CST);
    const pthread_t to = t[i % SPINNERS];

    if (i % 3 != 2) {
      CHECK(pthread_kill(to, signals[i % 5]) == 0);
      while (__atomic_load_n(&handled, __ATOMIC_SEQ_CST) == before)
        sched_yield();
    } else { /* the registers of a suspended thread, which it gets back */
      const mach_port_t port = pthread_mach_thread_np(to);
      arm_thread_state64_t state;
      mach_msg_type_number_t count = ARM_THREAD_STATE64_COUNT;

      CHECK(suspend(port) == KERN_SUCCESS);
      CHECK(get_state(port, ARM_THREAD_STATE64, (thread_state_t) &state, &count) == KERN_SUCCESS);
      if (state.__pc >= (uint64_t) spin + 32 && state.__pc < (uint64_t) spin_end) {
        CHECK(state.__x[9] == 1 && state.__x[10] == 0x1010 && state.__x[11] == 0x1111 && state.__x[12] == 0x1212 &&
              state.__x[13] == 0x1313);
        CHECK(set_state(port, ARM_THREAD_STATE64, (thread_state_t) &state, count) == KERN_SUCCESS);
      }
      CHECK(resume(port) == KERN_SUCCESS);
    }
  }

  setitimer(ITIMER_REAL, &off, 0);
  __atomic_store_n(&stop[1], 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < SPINNERS; i++)
    pthread_join(t[i], 0);
  CHECK(spun == counted);
  CHECK(elsewhere == 0);
}

/* Children, while other threads execute new instructions: fork copies the text in any state. */

static void *run_fork_sites(void *arg)
{
  (void) arg;
  while (!__atomic_load_n(&start, __ATOMIC_ACQUIRE))
    ;
  CHECK(fork_sites(words) == 0);
  return 0;
}

static void test_children(void)
{
  pthread_t t[3];

  start = words[0] = 0;
  for (int i = 0; i < 3; i++)
    CHECK(pthread_create(&t[i], 0, run_fork_sites, 0) == 0);
  __atomic_store_n(&start, 1, __ATOMIC_RELEASE);

  for (int i = 0; i < 12; i++) {
    static uint64_t own[2];
    char *argv[] = { "a64-patch", "child", 0 };
    extern char *program;
    int status = -1;
    pid_t pid = -1;

    own[0] = 0, own[1] = 7;
    switch (i % 3) {
      case 0:
        pid = fork();
        if (pid == 0) {
          test_signals(30);
          _exit(fork_sites(own) == 0 && own[0] == FORK_SITES && !failed ? 0 : 1);
        }
        break;
      case 1:
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        pid = vfork();
        if (pid == 0)
          _exit(fork_sites(own) == 0 && own[0] == FORK_SITES ? 0 : 1);
        break;
      case 2:
        CHECK(posix_spawn(&pid, program, 0, 0, argv, environ) == 0);
        break;
    }
    CHECK(pid > 0 && waitpid(pid, &status, 0) == pid && status == 0);
  }

  for (int i = 0; i < 3; i++)
    pthread_join(t[i], 0);
  CHECK(words[0] == 3 * FORK_SITES);
}

/* The program makes its text writable and executable for a moment while others run there. Then it has to see the
   instructions that it was built with. */

static void *run_protect_sites(void *arg)
{
  (void) arg;
  while (!__atomic_load_n(&start, __ATOMIC_ACQUIRE))
    ;
  for (int i = 0; i < 20; i++)
    CHECK(protect_sites(words) == 0);
  return 0;
}

static void test_protect(void)
{
  const size_t page = (size_t) getpagesize();
  char *text = (char *) ((uintptr_t) protect_sites & -page);
  /* The code can cross a page, but __DATA may begin behind it. */
  const size_t size = text + page < &text_end ? 2 * page : page;
  uint32_t *insn = (uint32_t *) (uintptr_t) protect_sites;
  pthread_t t[3];

  start = words[0] = 0;
  for (int i = 0; i < 3; i++)
    CHECK(pthread_create(&t[i], 0, run_protect_sites, 0) == 0);
  __atomic_store_n(&start, 1, __ATOMIC_RELEASE);
  for (int i = 0; i < 20; i++) {
    CHECK(mprotect(text, size, PROT_READ | PROT_WRITE | PROT_EXEC) == 0);
    CHECK(insn[4] == 0xf8bfc18e && insn[5] == 0xf829014d); /* ldapr, ldadd */
    sched_yield();
    CHECK(mprotect(text, size, PROT_READ | PROT_EXEC) == 0);
    usleep(200);
  }
  for (int i = 0; i < 3; i++)
    pthread_join(t[i], 0);
  CHECK(words[0] == 3 * 20 * PROTECT_SITES);
}

/* LSE with sp at the end of the stack: there is no room below it, and in a frame that is at the red zone of a handler.
   */

static uint64_t add_at_end_of_stack(void *sp, uint64_t *word)
{
  register uint64_t x0 __asm__("x0") = (uint64_t) sp;
  register uint64_t x1 __asm__("x1") = (uint64_t) word;
  register uint64_t x2 __asm__("x2") = 5;

  __asm__ volatile(".arch_extension lse\n"
                   "mov x3, sp\n\t"
                   "mov x4, #0\n"
                   "1:\n\t"
                   "mov sp, x0\n\t"
                   "ldaddal x2, x5, [x1]\n\t"
                   "ldadd x2, x6, [sp]\n\t"
                   "mov sp, x3\n\t"
                   "add x4, x4, #1\n\t"
                   "cmp x4, #4\n\t"
                   "b.ne 1b"
                   : "+r"(x0), "+r"(x2) : "r"(x1) : "x3", "x4", "x5", "x6", "cc", "memory");
  return x2;
}

static void test_end_of_stack(void)
{
  const size_t page = (size_t) getpagesize();
  char *p = mmap(0, 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  uint64_t word = 0;

  CHECK(p != MAP_FAILED && mprotect(p, page, PROT_NONE) == 0);
  for (int room = 0; room < 320; room += 16) {
    uint64_t *top = (uint64_t *) (void *) (p + page + room);

    *top = 100;
    word = 0;
    CHECK(add_at_end_of_stack(top, &word) == 5);
    CHECK(word == 20 && *top == 120);
  }
  munmap(p, 2 * page);
}

/* A handler that leaves with siglongjmp, and one that maps the memory: after that the instruction runs. */

static sigjmp_buf back;
static char *missing;

static void jump(int sig)
{
  (void) sig;
  siglongjmp(back, 1);
}

static void map_it(int sig)
{
  (void) sig;
  if (mprotect(missing, (size_t) getpagesize(), PROT_READ | PROT_WRITE))
    _exit(9);
}

__attribute__((noinline, target("lse"))) static uint64_t add(uint64_t *p)
{
  uint64_t old, one = 1;

  __asm__ volatile("ldaddal %1, %0, [%2]" : "=&r"(old) : "r"(one), "r"((uint64_t) p) : "memory");
  return old;
}

static void test_faults(void)
{
  const size_t page = (size_t) getpagesize();
  uint64_t word = 0;

  missing = mmap(0, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  for (int i = 0; i < 100; i++) {
    CHECK(add(&word) == (uint64_t) i);
    signal(SIGSEGV, jump);
    signal(SIGBUS, jump);
    if (sigsetjmp(back, 1) == 0) {
      add(i & 1 ? 0 : (uint64_t *) 64);
      CHECK(!"no fault");
    }

    signal(SIGSEGV, map_it);
    signal(SIGBUS, map_it);
    CHECK(mprotect(missing, page, i & 1 ? PROT_NONE : PROT_READ) == 0);
    CHECK(add((uint64_t *) (void *) missing) == (uint64_t) i);
  }
  signal(SIGSEGV, SIG_DFL);
  signal(SIGBUS, SIG_DFL);
  munmap(missing, page);
}

/* Code that the program writes itself stays as it is. */

static void test_generated(void)
{
  const size_t page = (size_t) getpagesize();
  uint32_t *code = mmap(0, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  uint64_t word = 0;

  code[0] = 0xf8210002; /* ldadd x1, x2, [x0] */
  code[1] = 0xaa0203e0; /* mov x0, x2 */
  code[2] = 0xd65f03c0; /* ret */
  CHECK(mprotect(code, page, PROT_READ | PROT_EXEC) == 0);
  sys_icache_invalidate(code, 12);
  for (uint64_t i = 0; i < 100; i++)
    CHECK(((uint64_t (*)(uint64_t *, uint64_t)) (uintptr_t) code)(&word, 3) == 3 * i);
  CHECK(code[0] == 0xf8210002);
}

char *program;

int main(int argc, char **argv)
{
  program = argv[0];
  if (getenv("ROUNDS"))
    rounds = atoi(getenv("ROUNDS"));
  if (argc > 1 && !strcmp(argv[1], "child"))
    return !(fork_sites(words) == 0 && words[0] == FORK_SITES);
  test_race();
  test_signals(rounds / 100);
  test_children();
  test_protect();
  test_end_of_stack();
  test_faults();
  test_generated();
  return failed;
}
