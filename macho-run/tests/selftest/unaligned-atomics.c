/* Atomic and ordered accesses of arm64 that are not aligned but stay inside 16 bytes: the CPUs of Apple do them. One that
   crosses the border gives SIGBUS, but not with dynarmic (NOBORDER=1). */
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef __aarch64__
int main(void) {
  printf("ok\n");
  return 0;
}
#else
enum { THREADS = 4, ROUNDS = 500 };

static sigjmp_buf jump;
static void* volatile where;
static int bad;
static char bytes[48] __attribute__((aligned(16)));

static void on_bus(int sig, siginfo_t* info, void* context) {
  where = info->si_addr;
  siglongjmp(jump, 1);
}

static void check(int ok, const char* what, uint64_t value) {
  if (!ok) {
    printf("%s: %#llx\n", what, (unsigned long long)value);
    bad = 1;
  }
}

/* The instruction INSN gets the address in x0, an operand in x1 and x2, and leaves its result in x1. */
#define DO(result, insn, at, one, two)                                                             \
  do {                                                                                             \
    register uint64_t x0 __asm__("x0") = (uint64_t)(at), x1 __asm__("x1") = (one), x2 __asm__("x2") = (two); \
    where = 0;                                                                                     \
    if (!sigsetjmp(jump, 1)) {                                                                     \
      __asm__ volatile(insn : "+r"(x1), "+r"(x2) : "r"(x0) : "x3", "x4", "memory");                \
      result = x1;                                                                                 \
    } else {                                                                                       \
      check(0, "SIGBUS of " insn, (uint64_t)where);                                                \
    }                                                                                              \
  } while (0)

static uint64_t get(int at) {
  uint64_t v;
  memcpy(&v, bytes + at, 8);
  return v;
}

static void* counts(void* arg) {
  for (int i = 0; i < ROUNDS; i++) {
    __asm__ volatile("1: ldaxr x9, [%0]\n add x9, x9, #1\n stlxr w10, x9, [%0]\n cbnz w10, 1b"
                     :
                     : "r"(bytes + 20)
                     : "x9", "x10", "memory");
    __asm__ volatile(".arch_extension lse\n ldaddal %1, x9, [%0]" : : "r"(bytes + 36), "r"(1ul) : "x9", "memory");
  }

  return arg;
}

int main(void) {
  struct sigaction sa = {.sa_sigaction = on_bus, .sa_flags = SA_SIGINFO};
  pthread_t t[THREADS];
  uint64_t r = 0;

  sigaction(SIGBUS, &sa, 0);

  for (int i = 0; i < 16; i++) {
    bytes[i] = (char)(i + 1);
  }

  DO(r, "ldar x1, [x0]", bytes + 4, 0, 0);
  check(r == 0x0c0b0a0908070605, "ldar", r);
  DO(r, "ldar w1, [x0]", bytes + 7, 0, 0);
  check(r == 0x0b0a0908, "ldar w", r);
  DO(r, "ldarh w1, [x0]", bytes + 7, 0, 0);
  check(r == 0x0908, "ldarh", r);
  DO(r, ".arch_extension rcpc\n ldapr x1, [x0]", bytes + 1, 0, 0);
  check(r == 0x0908070605040302, "ldapr", r);
  DO(r, "stlr x1, [x0]", bytes + 4, 0x1122334455667788, 0);
  check(get(4) == 0x1122334455667788 && bytes[3] == 4 && bytes[12] == 13, "stlr", get(4));
  DO(r, "stlrh w1, [x0]", bytes + 7, 0xabcd, 0);
  check(get(4) == 0x112233abcd667788, "stlrh", get(4));
  DO(r, "ldxr x3, [x0]\n add x3, x3, #1\n stxr w1, x3, [x0]", bytes + 4, 9, 0);
  check(r == 0 && get(4) == 0x112233abcd667789, "ldxr, stxr", get(4));
  memset(bytes, 0, 16);
  bytes[4] = 5;
  DO(r, ".arch_extension lse\n ldadd x1, x1, [x0]", bytes + 4, 7, 0);
  check(r == 5 && get(4) == 12, "ldadd", get(4));
  DO(r, ".arch_extension lse\n ldclral w1, w1, [x0]", bytes + 4, 4, 0);
  check(r == 12 && get(4) == 8, "ldclral", get(4));
  DO(r, ".arch_extension lse\n ldsmin w1, w1, [x0]", bytes + 4, 0xffffffff, 0);
  check(r == 8 && get(4) == 0xffffffff, "ldsmin", get(4));
  DO(r, ".arch_extension lse\n ldumaxh w1, w1, [x0]", bytes + 9, 0x1234, 0);
  check(r == 0 && get(8) == 0x123400, "ldumaxh", get(8));
  DO(r, ".arch_extension lse\n swpal x1, x1, [x0]", bytes + 3, 42, 0);
  check(get(3) == 42, "swpal", get(3));
  DO(r, ".arch_extension lse\n casal x1, x2, [x0]", bytes + 3, 42, 43);
  check(r == 42 && get(3) == 43, "casal", get(3));
  DO(r, ".arch_extension lse\n cas x1, x2, [x0]", bytes + 3, 42, 44);
  check(r == 43 && get(3) == 43, "cas of another value", get(3));

  /* across the border of 16 bytes */
  if (!getenv("NOBORDER")) {
    where = 0;

    if (!sigsetjmp(jump, 1)) {
      __asm__ volatile("ldar x9, [%0]" : : "r"(bytes + 12) : "x9", "memory");
      check(0, "ldar across 16 bytes: no signal", 0);
    }

    check(where == bytes + 12, "address of SIGBUS", (uint64_t)where);
  }

  memset(bytes, 0, sizeof bytes);

  for (int i = 0; i < THREADS; i++) {
    pthread_create(&t[i], 0, counts, 0);
  }

  for (int i = 0; i < THREADS; i++) {
    pthread_join(t[i], 0);
  }

  check(get(20) == THREADS * ROUNDS, "counter with ldaxr", get(20));
  check(get(36) == THREADS * ROUNDS, "counter with ldadd", get(36));

  if (!bad) {
    printf("ok\n");
  }

  return bad;
}
#endif
