// The instructions of pointer authentication, one by one. Prints what a CPU without FEAT_FPAC does, without the values
// of the signatures: run.sh compares the output under dynarmic with that under Unicorn. pacga prints its value, as both
// use the same key and algorithm.
#include <ptrauth.h>
#include <mach/mach.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ucontext.h>

#define COUNT(a) (int)(sizeof(a) / sizeof *(a))

static const uint64_t address = 0x123456780, other = 0x7ffe12345678;
static uint64_t faultAt, faultPc;

static void onFault(int sig, siginfo_t* info, void* context) {
  ucontext_t* c = context;

  (void)sig;
  faultAt = (uint64_t)info->si_addr;
  faultPc = arm_thread_state64_get_pc(c->uc_mcontext->__ss);
  arm_thread_state64_set_pc_fptr(c->uc_mcontext->__ss,
                                 ptrauth_sign_unauthenticated((void*)c->uc_mcontext->__ss.__x[19],
                                                              ptrauth_key_function_pointer, 0));
}

// Signs with SIGN, and authenticates with AUTH the result, one with a wrong modifier and one with a changed address.
#define PAIR(name, sign, auth)                                                                                         \
  static void name(void) {                                                                                             \
    static const uint64_t modifiers[] = {0, 1, 0xfedcba9876543210, 0x7fff00001000};                                    \
    int i, j, differ = 0, same = 0, rejected = 0;                                                                      \
    uint64_t v, r;                                                                                                     \
    for (i = 0; i < 200; i++) {                                                                                        \
      const uint64_t p = i % 2 ? address + (uint64_t)i * 8 : other - (uint64_t)i * 4096, m = modifiers[i / 2 % 4];     \
      __asm__ volatile("mov x17, %1\n mov x16, %2\n mov x30, %1\n" sign "\n mov %0, x17" : "=r"(v) : "r"(p), "r"(m)    \
                       : "x16", "x17", "x30");                                                                         \
      differ += v != p;                                                                                                \
      same += (v & 0x7fffffffffff) == p;                                                                               \
      __asm__ volatile("mov x17, %1\n mov x16, %2\n mov x30, %1\n" auth "\n mov %0, x17" : "=r"(r) : "r"(v), "r"(m)    \
                       : "x16", "x17", "x30");                                                                         \
      if (r != p) {                                                                                                    \
        printf("%s: not the pointer again\n", #name);                                                                  \
      }                                                                                                                \
      for (j = 0; j < 2; j++) {                                                                                        \
        __asm__ volatile("mov x17, %1\n mov x16, %2\n mov x30, %1\n" auth "\n mov %0, x17" : "=r"(r)                   \
                         : "r"(j ? v : v ^ 16), "r"(j ? m ^ 0x100 : m) : "x16", "x17", "x30");                         \
        rejected += r >> 47 != 0 && (r & 0x7fffffffffff) == (j ? p : p ^ 16);                                          \
      }                                                                                                                \
    }                                                                                                                  \
    printf("%s: signed %s, address kept %d, rejected %s\n", #name, differ > 180 ? "yes" : "no", same,                  \
           rejected > 380 ? "yes" : rejected ? "some" : "no");                                                         \
  }

PAIR(ia, "pacia x17, x16", "autia x17, x16")
PAIR(ib, "pacib x17, x16", "autib x17, x16")
PAIR(da, "pacda x17, x16", "autda x17, x16")
PAIR(db, "pacdb x17, x16", "autdb x17, x16")
PAIR(ia1716, "pacia1716", "autia1716")
PAIR(ib1716, "pacib1716", "autib1716")
PAIR(iaHint, "pacia1716", "autia x17, x16")
PAIR(ibHint, "pacib x17, x16", "autib1716")

// With the modifier zero, or sp in the hints for lr. The second instruction undoes the first one.
#define UNDO(text, a, b)                                                                                               \
  {                                                                                                                    \
    uint64_t v, r;                                                                                                     \
    __asm__ volatile("mov x17, %2\n mov x30, %2\n" a "\n eor %0, x17, x30\n" b "\n eor %1, x17, x30\n"                 \
                     : "=&r"(v), "=&r"(r) : "r"(address) : "x16", "x17", "x30");                                       \
    printf("%s: signed %s, undone %s\n", text, v ? "yes" : "no", r ? "no" : "yes");                                    \
  }

// A jump through a pointer that JUMP authenticates. GOOD: signed by SIGN; else the address without a signature.
#define JUMP(text, sign, jump, good)                                                                                   \
  {                                                                                                                    \
    uint64_t r = 0;                                                                                                    \
    faultAt = faultPc = 0;                                                                                             \
    __asm__ volatile("adr x19, 2f\n adr x17, 1f\n mov x16, #77\n mov x0, #0\n mov x30, #0\n" good "\n" jump            \
                     "\n b 2f\n 1: mov x0, #1\n 2: mov %0, x0\n"                                                       \
                     : "=r"(r) : : "x0", "x16", "x17", "x19", "x30", "memory");                                        \
    printf("%s: reached %d, fault at the target %d, pc %d\n", text, (int)r, faultAt >> 47 != 0, faultPc == faultAt);    \
  }

#define JUMPS(text, sign, jump)                                                                                        \
  JUMP(text, sign, jump, sign)                                                                                         \
  JUMP(text " unsigned", sign, jump, "")

// What Unicorn 2.1.4 does wrong: ldraa and ldrab, which it authenticates with sp instead of zero, a pointer that is
// signed twice, which can be valid, and a data address with a tag in the top byte.
static int loads(void) {
  static uint64_t values[8] = {10, 11, 12, 13, 14, 15, 16, 17};
  static const struct {
    int value, base;
  } expected[] = { // the base points to values[4] before
      {14, 4}, {15, 4}, {10, 4}, {16, 6}, {13, 3}, {17, 4}, {12, 2}};
  int i, failed = 0;

  for (i = 0; i < COUNT(expected); i++) {
    uint64_t v = 0, base = (uint64_t)&values[4], a, b;

    __asm__("pacdza %0" : "=r"(a) : "0"(base));
    __asm__("pacdzb %0" : "=r"(b) : "0"(base));
    switch (i) {
      case 0: __asm__ volatile("ldraa %0, [%1]" : "=r"(v), "+r"(a)); break;
      case 1: __asm__ volatile("ldraa %0, [%1, #8]" : "=r"(v), "+r"(a)); break;
      case 2: __asm__ volatile("ldraa %0, [%1, #-32]" : "=r"(v), "+r"(a)); break;
      case 3: __asm__ volatile("ldraa %0, [%1, #16]!" : "=&r"(v), "+r"(a)); break;
      case 4: __asm__ volatile("ldraa %0, [%1, #-8]!" : "=&r"(v), "+r"(a)); break;
      case 5: __asm__ volatile("ldrab %0, [%1, #24]" : "=r"(v), "+r"(b)); break;
      case 6: __asm__ volatile("ldrab %0, [%1, #-16]!" : "=&r"(v), "+r"(b)); break;
    }

    base = i < 5 ? a : b;

    if (expected[i].base == 4) { // still signed
      __asm__("xpacd %0" : "+r"(base));
    }

    if ((int)v != expected[i].value || base != (uint64_t)&values[expected[i].base]) {
      printf("ldra %d: loaded %d, base 0x%llx\n", i, (int)v, (unsigned long long)base);
      failed = 1;
    }
  }

  uint64_t base = (uint64_t)values, now, reached = 1;
  faultAt = 0;
  __asm__ volatile("adr x19, 1f\n mov x0, %2\n pacdza x0\n mov x2, x0\n ldrab x1, [x0, #8]!\n mov %0, #2\n 1:\n"
                   " eor %1, x0, x2" : "+r"(reached), "=r"(now) : "r"(base) : "x0", "x1", "x2", "x19", "memory");

  if (reached != 1 || now || !faultAt) {
    printf("ldrab with the wrong key: loaded %d, base changed by 0x%llx\n", reached == 2, (unsigned long long)now);
    failed = 1;
  }

  __asm__ volatile("mov x17, %1\n mov x16, #7\n pacda x17, x16\n pacda x17, x16\n autda x17, x16\n mov %0, x17"
                   : "=r"(now) : "r"(address) : "x16", "x17");
  if (now == address) {
    printf("a pointer that was signed twice is valid\n");
    failed = 1;
  }

  __asm__ volatile("ldr %0, [%1]" : "=r"(now) : "r"((uint64_t)&values[2] | 0xabull << 56));
  if (now != 12) {
    printf("address with a tag: loaded %d\n", (int)now);
    failed = 1;
  }

  return failed;
}

int main(int argc, char** argv) {
  static const uint64_t words[] = {0, 1, 0x123456789abcdef0, ~0ull, 0x8000000000000000};
  struct sigaction sa;
  uint64_t v;
  int i, k;

  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = onFault;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, NULL);
  sigaction(SIGBUS, &sa, NULL);

  if (argc > 1 && !strcmp(argv[1], "loads")) {
    return loads();
  }

  ia(), ib(), da(), db(), ia1716(), ib1716(), iaHint(), ibHint();
  UNDO("paciza", "paciza x17", "autiza x17")
  UNDO("pacizb", "pacizb x17", "autizb x17")
  UNDO("pacdza", "pacdza x17", "autdza x17")
  UNDO("pacdzb", "pacdzb x17", "autdzb x17")
  UNDO("paciasp", "paciasp", "autiasp")
  UNDO("pacibsp", "pacibsp", "autibsp")
  UNDO("paciaz", "paciaz", "autiaz")
  UNDO("pacibz", "pacibz", "autibz")
  UNDO("paciaz and autiza", "paciaz", "autiza x30")
  UNDO("pacib sp and autibsp", "pacib x30, sp", "autibsp")
  UNDO("xpaci", "pacia x17, x16", "xpaci x17")
  UNDO("xpacd", "pacda x17, x16", "xpacd x17")
  UNDO("xpaclri", "paciasp", "xpaclri")

  JUMPS("braa", "pacia x17, x16", "braa x17, x16")
  JUMPS("brab", "pacib x17, x16", "brab x17, x16")
  JUMPS("braaz", "paciza x17", "braaz x17")
  JUMPS("brabz", "pacizb x17", "brabz x17")
  JUMPS("blraa", "pacia x17, x16", "blraa x17, x16")
  JUMPS("blrab", "pacib x17, x16", "blrab x17, x16")
  JUMPS("blraaz", "paciza x17", "blraaz x17")
  JUMPS("blrabz", "pacizb x17", "blrabz x17")
  JUMPS("blraa sp", "pacia x17, sp", "blraa x17, sp")
  JUMPS("retaa", "pacia x17, sp", "mov x30, x17\n retaa")
  JUMPS("retab", "pacib x17, sp", "mov x30, x17\n retab")
  JUMP("ret with a signature", "", "ret x17", "pacia x17, x16")
  JUMP("ret after a failure", "", "autia x17, x16\n ret x17", "")
  JUMP("br after a failure", "", "autib x17, x16\n br x17", "")

  for (i = 0; i < COUNT(words); i++) {
    for (k = 0; k < COUNT(words); k++) {
      __asm__ volatile("pacga %0, %1, %2" : "=r"(v) : "r"(words[i]), "r"(words[k]));
      printf("pacga %016llx\n", (unsigned long long)v);
    }
  }

  return 0;
}
