/* The emulation (src/native-runner/emulate-aarch64.c) against the CPU: each instruction runs twice from the same state,
 * with random registers and operands. All registers and the memory must be the same afterwards. Skips the instructions
 * that the CPU lacks. The addresses are aligned: a CPU with LSE2 accepts some that the emulation does not. */
#include "../../src/native-runner/emulate-aarch64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/mman.h>

struct regs {
  uint64_t x[32]; /* x0 ... x30, sp */
  uint64_t v[32][2];
  uint64_t host_sp;
};

extern char run_insn_begin[], run_insn_slot[], run_insn_end[]; /* run-insn-aarch64.S */

static char* code;

static void run_insn(uint32_t insn, struct regs* r) {
  char* slot = code + (run_insn_slot - run_insn_begin);

  memcpy(slot, &insn, 4);
  __builtin___clear_cache(slot, slot + 4);
  ((void (*)(struct regs*))code)(r);
}

static uint64_t random64(void) {
  static uint64_t s = 0x9e3779b97f4a7c15;

  s ^= s << 13;
  s ^= s >> 7;
  s ^= s << 17;
  return s * 0x2545f4914f6cdd1d;
}

static unsigned below(unsigned n) {
  return (unsigned)(random64() >> 32) % n;
}

/* Half of the bytes, halfwords, words or doublewords are at the ends of the ranges of numbers. */
static uint64_t random_value(void) {
  static const uint64_t edges[] = {0, 1, 0x7f, 0x80, 0xff, 0x7fff, 0x8000, 0xffff, 0x7fffffff, 0x80000000, 0xffffffff,
                                   0x7fffffffffffffff, 0x8000000000000000, 0xffffffffffffffff, 0x8080808080808080,
                                   0x7f7f7f7f7f7f7f7f, 0x7f807f807f807f80};

  return below(2) ? random64() : edges[below(sizeof edges / sizeof edges[0])];
}

/* run_insn needs x28 and x29. Few registers, so that they are often the same. */
static unsigned random_reg(void) {
  static const unsigned few[] = {0, 1, 2, 3, 30, 31};
  unsigned r = below(2) ? few[below(6)] : below(32);

  return r == 28 || r == 29 ? 31 : r;
}

enum operands { ATOMIC, CAS, CASP, LOAD, OFFSET, VECTOR };

static const struct group {
  const char* name;
  unsigned long hwcap;
  uint32_t insn, random; /* RANDOM: the bits besides the registers that are free */
  enum operands operands;
} groups[] = {
    {"ldadd ... ldumin", 1ul << 8, 0x38200000, 0xc0c07000, ATOMIC},
    {"swp", 1ul << 8, 0x38208000, 0xc0c00000, ATOMIC},
    {"cas", 1ul << 8, 0x08a07c00, 0xc0408000, CAS},
    {"casp", 1ul << 8, 0x08207c00, 0x40408000, CASP},
    {"ldapr", 1ul << 15, 0x38bfc000, 0xc0000000, LOAD},
    {"ldapur, stlur", 1ul << 26, 0x19000000, 0xc05ff000, OFFSET},
    {"ldapurs", 1ul << 26, 0x19800000, 0x405ff000, OFFSET},
    {"ldapursw", 1ul << 26, 0x99800000, 0x001ff000, OFFSET},
    {"eor3", 1ul << 17, 0xce000000, 0x00007c00, VECTOR},
    {"bcax", 1ul << 17, 0xce200000, 0x00007c00, VECTOR},
    {"rax1", 1ul << 17, 0xce608c00, 0, VECTOR},
    {"xar", 1ul << 17, 0xce800000, 0x0000fc00, VECTOR},
    {"xar #0", 1ul << 17, 0xce800000, 0, VECTOR},
    {"udot, sdot", 1ul << 20, 0x0e809400, 0x60000000, VECTOR},
    {"udot, sdot by element", 1ul << 20, 0x0f80e000, 0x60200800, VECTOR},
};

#define MEMORY 1024 /* the accesses are in the middle of it */
static _Alignas(16) unsigned char memory[MEMORY], before[MEMORY], emulated[MEMORY];

static int check(const struct group* g) {
  uint32_t insn = g->insn | ((uint32_t)random64() & g->random);
  unsigned rd = random_reg(), rn = random_reg(), rm = random_reg();
  unsigned size = insn >> 30, bytes = 1u << size;
  struct regs start, cpu, emu;
  struct emu_state s = {emu.x, emu.v};

  for (int i = 0; i < 32; i++) {
    start.x[i] = random_value();
    start.v[i][0] = random_value();
    start.v[i][1] = random_value();
  }
  start.host_sp = 0;
  for (int i = 0; i < MEMORY; i += 8) {
    uint64_t value = random_value();

    memcpy(memory + i, &value, 8);
  }

  if (g->operands == CASP) {
    rd &= ~1u, rm &= ~1u;
    rd = rd == 28 ? 26 : rd, rm = rm == 28 ? 26 : rm;
    bytes = size & 1 ? 16 : 8;
  }

  if (g->operands != VECTOR) {
    unsigned char* p = memory + MEMORY / 2;

    if (rn != 31)
      p += below(16 / bytes) * bytes;

    if (g->operands == OFFSET) {
      int offset = (int)(insn << 11) >> 23;

      if (rn == 31) /* sp is aligned, so the offset must be */
        insn &= ~((bytes - 1) << 12);
      else
        p -= offset & (int)(bytes - 1);
    }

    /* Half of the comparisons succeed, with garbage above the value. */
    if ((g->operands == CAS || g->operands == CASP) && below(2)) {
      if (g->operands == CASP) {
        for (unsigned i = 0; i < 2; i++)
          if (rm + i != 31) {
            start.x[rm + i] = random64();
            memcpy(&start.x[rm + i], p + i * bytes / 2, bytes / 2);
          }
      } else if (rm != 31) {
        start.x[rm] = random64();
        memcpy(&start.x[rm], p, bytes);
      }
    }

    start.x[rn] = (uint64_t)p;
  } else {
    start.x[31] = (uint64_t)memory + MEMORY / 2;
  }
  if (rn != 31)
    start.x[31] = (uint64_t)memory + MEMORY / 2;

  insn |= rd | rn << 5;
  if (g->operands == ATOMIC || g->operands == CAS || g->operands == CASP || g->operands == VECTOR)
    insn |= rm << 16;

  memcpy(before, memory, MEMORY);
  emu = start;
  enum emu_result result = emulate_insn(insn, &s);
  memcpy(emulated, memory, MEMORY);
  memcpy(memory, before, MEMORY);
  cpu = start;
  run_insn(insn, &cpu);

  if (result == EMU_DONE && !memcmp(cpu.x, emu.x, sizeof cpu.x) && !memcmp(cpu.v, emu.v, sizeof cpu.v) &&
      !memcmp(memory, emulated, MEMORY))
    return 0;

  printf("%s: 0x%08x: result %d\n", g->name, (unsigned)insn, (int)result);
  for (int i = 0; i < 32; i++) {
    if (cpu.x[i] != emu.x[i])
      printf("  x%d: %#llx, CPU %#llx, before %#llx\n", i, (unsigned long long)emu.x[i], (unsigned long long)cpu.x[i],
             (unsigned long long)start.x[i]);
    for (int j = 0; j < 2; j++)
      if (cpu.v[i][j] != emu.v[i][j])
        printf("  v%d.d[%d]: %#llx, CPU %#llx\n", i, j, (unsigned long long)emu.v[i][j],
               (unsigned long long)cpu.v[i][j]);
  }
  for (int i = 0; i < MEMORY; i++)
    if (memory[i] != emulated[i])
      printf("  memory+%d: %#x, CPU %#x, before %#x\n", i, emulated[i], memory[i], before[i]);
  return 1;
}

int main(int argc, char** argv) {
  const int n = argc > 1 ? atoi(argv[1]) : 100000;
  int failed = 0;

  code = mmap(0, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (code == MAP_FAILED) {
    perror("mmap");
    return 1;
  }
  memcpy(code, run_insn_begin, (size_t)(run_insn_end - run_insn_begin));
  __builtin___clear_cache(code, code + 4096);

  for (unsigned i = 0; i < sizeof groups / sizeof groups[0]; i++) {
    int bad = 0;

    if (!(getauxval(AT_HWCAP) & groups[i].hwcap)) {
      printf("%s: skipped, the CPU lacks it\n", groups[i].name);
      continue;
    }

    for (int k = 0; k < n && bad < 3; k++)
      bad += check(&groups[i]);
    printf("%s: %s\n", groups[i].name, bad ? "FAILED" : "ok");
    failed |= bad;
  }

  return failed != 0;
}
