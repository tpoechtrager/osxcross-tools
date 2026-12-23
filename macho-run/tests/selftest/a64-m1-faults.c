/* A fault of an instruction of LSE, RCpc or RCpc2 is that of the instruction itself, also when macho-run --native
   emulates it or has replaced it: the signal, si_code, si_addr, the pc, the kind of access and unchanged registers. The
   unaligned addresses cross a boundary of 16 bytes, because a CPU with LSE2 accepts the others. */
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>

#define M1 __attribute__((noinline, target("lse,rcpc,rcpc-immo")))
#define READ 0
#define WRITE 1

static volatile struct {
  int count, sig, code, write;
  uint32_t esr;
  uint64_t addr, pc, sp, x[6];
} got;
static uint64_t insn_pc; /* of the instruction of the running test */
static int failed;
/* Execute each instruction twice without a fault before the one with a fault, so that macho-run has replaced it. */
static int replaced;
static _Alignas(16) char good[64];

static void on_fault(int sig, siginfo_t *si, void *context)
{
  mcontext_t mc = ((ucontext_t *) context)->uc_mcontext;

  got.count++;
  got.sig = sig;
  got.code = si->si_code;
  got.addr = (uint64_t) si->si_addr;
  got.esr = mc->__es.__esr;
  got.write = got.esr >> 6 & 1; /* WnR */
  got.pc = mc->__ss.__pc;
  got.sp = mc->__ss.__sp;
  for (int i = 0; i < 6; i++)
    got.x[i] = mc->__ss.__x[i];
  mc->__ss.__pc += 4;
}

static const uint64_t start[6] = { 0x1111111122222222, 0x3333333344444444, 0, 0x5555555566666666, 0x7777777788888888,
                                   0x99999999aaaaaaaa };

static void expect(const char *insn, const uint64_t *after, int sig, int code, uint64_t addr, int write, uint64_t x2)
{
  int ok = got.count == 1 && got.sig == sig && got.code == code && got.addr == addr && got.pc == insn_pc;

  if (sig != SIGILL)
    ok = ok && got.write == write && got.esr >> 26 == 0x24; /* data abort */
  for (int i = 0; i < 6; i++)
    ok = ok && got.x[i] == (i == 2 ? x2 : start[i]) && after[i] == got.x[i];
  if (!ok) {
    printf("%s: %d faults, signal %d, code %d, address %#llx, write %d, esr %#x, pc %+lld; expected %d, %d, %#llx, %d\n",
           insn, got.count, got.sig, got.code, (unsigned long long) got.addr, got.write, got.esr,
           (long long) (got.pc - insn_pc), sig, code, (unsigned long long) addr, write);
    for (int i = 0; i < 6; i++)
      printf("  x%d %#llx\n", i, (unsigned long long) got.x[i]);
    failed = 1;
  }
  got.count = 0;
}

/* Runs INSN with x0 to x5 set, x2 to BASE, between BEFORE and BEHIND. */
#define TRY_BETWEEN(before, insn, behind, base, sig, code, addr, write)                                                \
  for (volatile int left = replaced ? 2 : 0; left >= 0; left--) { /* volatile: one copy of INSN */                     \
    register uint64_t x0 __asm__("x0") = start[0];                                                                     \
    register uint64_t x1 __asm__("x1") = start[1];                                                                     \
    register uint64_t x2 __asm__("x2") = left ? (uint64_t) good + 16 : (uint64_t) (base);                              \
    register uint64_t x3 __asm__("x3") = start[3];                                                                     \
    register uint64_t x4 __asm__("x4") = start[4];                                                                     \
    register uint64_t x5 __asm__("x5") = start[5];                                                                     \
    __asm__ volatile("adr x9, 1f\n\tstr x9, [%6]\n\t" before "\n1:\n\t" insn "\n\t" behind                             \
                     : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3), "+r"(x4), "+r"(x5) : "r"(&insn_pc) : "x9", "memory");   \
    uint64_t after[6] = { x0, x1, x2, x3, x4, x5 };                                                                    \
    if (left == 0)                                                                                                     \
      expect(insn " (" #base ")", after, sig, code, (uint64_t) (addr), write, (uint64_t) (base));                      \
    else                                                                                                               \
      failed |= got.count != 0;                                                                                        \
  }

#define TRY(insn, base, sig, code, addr, write) TRY_BETWEEN("", insn, "", base, sig, code, addr, write)

/* An address that an instruction can neither read nor write: the read is what is reported. */
#define TRY_ALL(base, sig, code)                                                                                       \
  do {                                                                                                                 \
    TRY("ldaddal x0, x1, [x2]", base, sig, code, base, READ);                                                          \
    TRY("ldsminb w0, w1, [x2]", base, sig, code, base, READ);                                                          \
    TRY("swpal w0, w1, [x2]", base, sig, code, base, READ);                                                            \
    TRY("cas x0, x1, [x2]", base, sig, code, base, READ);                                                              \
    TRY("casp x0, x1, x4, x5, [x2]", base, sig, code, base, READ);                                                     \
    TRY("casp w0, w1, w4, w5, [x2]", base, sig, code, base, READ);                                                     \
    TRY("ldapr x0, [x2]", base, sig, code, base, READ);                                                                \
    TRY("ldapursh x0, [x2, #-2]", base, sig, code, (base) - 2, READ);                                                  \
    TRY("stlur x0, [x2, #-8]", base, sig, code, (base) - 8, WRITE);                                                    \
  } while (0)

M1 static void test(char *unmapped, char *none, char *readonly, char *data)
{
  TRY_ALL(unmapped, SIGSEGV, SEGV_MAPERR);
  TRY_ALL(none, SIGBUS, 2);

  /* A comparison that fails needs the permission to write too. */
  TRY("ldclr x0, x1, [x2]", readonly, SIGBUS, 2, readonly, WRITE);
  TRY("cas x0, x1, [x2]", readonly, SIGBUS, 2, readonly, WRITE);
  TRY("casb w0, w1, [x2]", readonly, SIGBUS, 2, readonly, WRITE);
  TRY("casp x0, x1, x4, x5, [x2]", readonly, SIGBUS, 2, readonly, WRITE);
  TRY("casp w0, w1, w4, w5, [x2]", readonly, SIGBUS, 2, readonly, WRITE);
  TRY("stlurb w0, [x2, #1]", readonly, SIGBUS, 2, readonly + 1, WRITE);

  TRY("ldadd x0, x1, [x2]", data + 12, SIGBUS, BUS_ADRALN, data + 12, READ);
  TRY("swph w0, w1, [x2]", data + 15, SIGBUS, BUS_ADRALN, data + 15, READ);
  TRY("cas w0, w1, [x2]", data + 13, SIGBUS, BUS_ADRALN, data + 13, READ);
  TRY("casp x0, x1, x4, x5, [x2]", data + 8, SIGBUS, BUS_ADRALN, data + 8, READ);
  TRY("ldaprh w0, [x2]", data + 15, SIGBUS, BUS_ADRALN, data + 15, READ);
  if (replaced) /* by a store that need not be aligned */
    return;
  TRY("stlur w0, [x2, #5]", data + 8, SIGBUS, BUS_ADRALN, data + 13, WRITE);

  /* sp has to be aligned to 16 bytes also for the access of a byte. */
  TRY_BETWEEN("sub sp, sp, #8", "ldaprb w0, [sp]", "add sp, sp, #8", data, SIGBUS, BUS_ADRALN, got.sp, READ);
  TRY_BETWEEN("sub sp, sp, #8", "stlur x0, [sp, #8]", "add sp, sp, #8", data, SIGBUS, BUS_ADRALN, got.sp, READ);
  failed |= got.sp % 16 != 8;

  TRY("udf #0", data, SIGILL, ILL_ILLOPC, insn_pc, READ);
}

int main(void)
{
  static _Alignas(16) char data[32], stack[65536];
  const size_t page = (size_t) getpagesize();
  char *p = mmap(0, 6 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  struct sigaction sa;
  stack_t ss = { .ss_sp = stack, .ss_size = sizeof stack };

  if (p == MAP_FAILED || munmap(p + page, page) || mprotect(p + 3 * page, page, PROT_NONE) ||
      mprotect(p + 5 * page, page, PROT_READ))
    return 2;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = on_fault;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigaltstack(&ss, 0);
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
  sigaction(SIGILL, &sa, 0);

  /* 16 bytes into the page, so that the negative offsets stay in it. */
  for (replaced = 0; replaced < 2; replaced++)
    test(p + page + 16, p + 3 * page + 16, p + 5 * page, data);
  for (int i = 0; i < 32; i++)
    failed |= data[i];
  return failed;
}
