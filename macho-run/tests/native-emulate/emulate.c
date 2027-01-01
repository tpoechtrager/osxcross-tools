/* The emulation (src/native-runner/emulate-aarch64.c) against the CPU: each instruction runs twice from the same state,
 * with random registers and operands. All registers, FPSR, FPCR, NZCV and the memory must be the same afterwards. Skips
 * the instructions that the CPU lacks. The addresses are aligned: a CPU with LSE2 accepts some that the emulation does
 * not. Instructions that leave more than registers and memory behind (DIT, SSBS, dc cvap, pointer authentication) have
 * tests of their own, see check_state().
 *
 * emulate [RUNS [NAME]]: RUNS per group (100000), only the groups whose name contains NAME.
 * emulate --checksum [RUNS [NAME]]: runs the vector groups in the emulation only, on any arm64 CPU, and prints a
 * checksum of the results of each. It must be the same as on a CPU that has the instructions. With CHECKSUM_RUNS, the
 * default here, it must be the one in the table below.
 * emulate --all [STEP [NAME]]: every instruction of FP16 with one operand, with all rounding modes, with and without DN
 * and FZ16, with every STEPth value (1: with all). */
#define _GNU_SOURCE
#include "../../src/native-runner/emulate-aarch64.h"
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <ucontext.h>

struct regs {
  uint64_t x[32]; /* x0 ... x30, sp */
  uint64_t v[32][2];
  uint64_t host_sp;
  uint64_t fpsr, fpcr, nzcv, host_fpcr;
};

extern char run_insn_begin[], run_insn_slot[], run_insn_end[]; /* run-insn-aarch64.S */

static char* code;

static void run_insn(uint32_t insn, struct regs* r) {
  char* slot = code + (run_insn_slot - run_insn_begin);

  memcpy(slot, &insn, 4);
  __builtin___clear_cache(slot, slot + 4);
  ((void (*)(struct regs*))code)(r);
}

static uint64_t seed;

static uint64_t random64(void) {
  seed ^= seed << 13;
  seed ^= seed >> 7;
  seed ^= seed << 17;
  return seed * 0x2545f4914f6cdd1d;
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

/* A floating-point number of BITS bits: the special values, numbers near 1 (so that sums cancel and the low bits of a
 * result matter), numbers with few bits in the mantissa (results halfway between two numbers) and any bits. */
static uint64_t random_float(unsigned bits) {
  const unsigned mantissa = bits == 16 ? 10 : bits == 32 ? 23 : 52;
  const uint64_t top = (1ull << (bits - 1 - mantissa)) - 1, bias = top >> 1;
  const uint64_t fraction = (1ull << mantissa) - 1;
  uint64_t sign = random64() & 1, exponent, m = random64() & fraction;

  switch (below(12)) {
    case 0: /* zero */
      exponent = 0, m = 0;
      break;
    case 1: /* subnormal */
      exponent = 0, m >>= below(mantissa);
      break;
    case 2: /* infinity */
      exponent = top, m = 0;
      break;
    case 3: /* NaN: quiet or signaling */
      exponent = top, m |= 1;
      break;
    case 4: /* the ends of the range */
      exponent = below(2) ? 1 + below(3) : top - 1 - below(3);
      if (below(2))
        m = below(2) ? fraction : 0;
      break;
    case 5:
    case 6:
    case 7: /* few bits */
      exponent = bias - 2 + below(5);
      m &= below(2) ? fraction << (mantissa - 1 - below(4)) : 1ull << below(mantissa) | 1ull << below(mantissa);
      break;
    case 8:
      exponent = bias - 3 + below(7);
      break;
    case 9: /* around the limits of the integers */
      exponent = bias + 29 + below(36);
      exponent = exponent < top ? exponent : bias + below(16);
      if (below(2))
        m &= fraction << below(mantissa);
      break;
    case 10: /* products that overflow or underflow */
      exponent = below(2) ? bias / 2 - 4 + below(mantissa + 8) : bias + bias / 2 - 4 + below(8);
      break;
    default:
      exponent = random64() & top;
      break;
  }

  return sign << (bits - 1) | exponent << mantissa | (m & fraction);
}

/* An integer of any size with few bits: often halfway between two numbers in half precision. */
static uint64_t random_integer(void) {
  uint64_t value = random64() & random64() & random64();

  if (below(4))
    value >>= below(64);
  return below(4) ? value : -value;
}

/* A signed integer of BITS bits, often at an end of the range, where results saturate. */
static uint64_t random_lane(unsigned bits) {
  const uint64_t min = 1ull << (bits - 1), edges[] = {min, min + 1, min - 1, min - 2, ~0ull, 0, 1, min >> 1};
  const uint64_t value = below(2) ? random64() : edges[below(sizeof edges / sizeof edges[0])];

  return value & (~0ull >> (64 - bits));
}

#define MIXED 1 /* half or single precision in each register */

/* 64 bits of numbers: floating-point numbers of LANES bits if that is positive, integers of -LANES bits if it is
 * negative, random_value() if it is 0. */
static uint64_t random_vector(int lanes) {
  const unsigned bits = (unsigned)abs(lanes);
  uint64_t value = 0;

  if (!bits)
    return random_value();
  for (unsigned i = 0; i < 64; i += bits)
    value |= (lanes > 0 ? random_float(bits) : random_lane(bits)) << i;
  return value;
}

/* run_insn needs x28 and x29. Few registers, so that they are often the same. */
static unsigned random_reg(void) {
  static const unsigned few[] = {0, 1, 2, 3, 30, 31};
  unsigned r = below(2) ? few[below(6)] : below(32);

  return r == 28 || r == 29 ? 31 : r;
}

/* UNARY has one vector register, or one and a general one: Rm is part of the instruction. COMPARE has no Rd,
 * COMPARE_ZERO only Rn, IMMEDIATE only Rd and NO_REGISTERS none. */
enum operands { ATOMIC, CAS, CASP, LOAD, OFFSET, VECTOR, UNARY, COMPARE, COMPARE_ZERO, IMMEDIATE, NO_REGISTERS };

/* Changes of the test data, of the name or of a group change the checksum. */
#define CHECKSUM_RUNS 10000

#define HALF (1ul << 9 | 1ul << 10) /* scalar and vector */
#define SECOND(bits) ((bits) | 1ul << 63) /* of AT_HWCAP2 */

static int cpu_has(unsigned long hwcap) {
  unsigned long bits = hwcap & ~(1ul << 63);

  return (getauxval(hwcap >> 63 ? AT_HWCAP2 : AT_HWCAP) & bits) == bits;
}

static const struct group {
  const char* name;
  unsigned long hwcap;
  uint32_t insn, random; /* RANDOM: the bits besides the registers that are free, without the reserved encodings */
  enum operands operands;
  int lanes; /* what the vector registers hold, see random_vector() */
  uint64_t checksum; /* of the vector groups, from a CPU on which the emulation agrees with the instructions */
} groups[] = {
    {"ldadd ... ldumin", 1ul << 8, 0x38200000, 0xc0c07000, ATOMIC, 0, 0},
    {"swp", 1ul << 8, 0x38208000, 0xc0c00000, ATOMIC, 0, 0},
    {"cas", 1ul << 8, 0x08a07c00, 0xc0408000, CAS, 0, 0},
    {"casp", 1ul << 8, 0x08207c00, 0x40408000, CASP, 0, 0},
    {"ldapr", 1ul << 15, 0x38bfc000, 0xc0000000, LOAD, 0, 0},
    {"ldapur, stlur", 1ul << 26, 0x19000000, 0xc05ff000, OFFSET, 0, 0},
    {"ldapurs", 1ul << 26, 0x19800000, 0x405ff000, OFFSET, 0, 0},
    {"ldapursw", 1ul << 26, 0x99800000, 0x001ff000, OFFSET, 0, 0},
    {"eor3", 1ul << 17, 0xce000000, 0x00007c00, VECTOR, 0, 0x5f96d15fb4b1d21f},
    {"bcax", 1ul << 17, 0xce200000, 0x00007c00, VECTOR, 0, 0x455e965c64887232},
    {"rax1", 1ul << 17, 0xce608c00, 0, VECTOR, 0, 0x5bb28e82fae367d7},
    {"xar", 1ul << 17, 0xce800000, 0x0000fc00, VECTOR, 0, 0xebf3c9ed71e42520},
    {"xar #0", 1ul << 17, 0xce800000, 0, VECTOR, 0, 0x83b36915f58f711b},
    {"udot, sdot", 1ul << 20, 0x0e809400, 0x60000000, VECTOR, 0, 0xe4863f7084a61c61},
    {"udot, sdot by element", 1ul << 20, 0x0f80e000, 0x60200800, VECTOR, 0, 0xaa7b62eafff6e5e2},
    {"fjcvtzs", 1ul << 13, 0x1e7e0000, 0, UNARY, 64, 0xe42eee3caee46f84},
    {"fcmla .s", 1ul << 14, 0x2e80c400, 0x40001800, VECTOR, 32, 0xbf58d714eeb41446},
    {"fcmla .d", 1ul << 14, 0x6ec0c400, 0x00001800, VECTOR, 64, 0x2746b63cef574893},
    {"fcadd .s", 1ul << 14, 0x2e80e400, 0x40001000, VECTOR, 32, 0x2231f5681b101037},
    {"fcadd .d", 1ul << 14, 0x6ec0e400, 0x00001000, VECTOR, 64, 0x4eec36f49bd45728},
    {"fcmla .h", 1ul << 14, 0x2e40c400, 0x40001800, VECTOR, 16, 0x3d2d801c1a9640aa},
    {"fcadd .h", 1ul << 14, 0x2e40e400, 0x40001000, VECTOR, 16, 0xae0949ff5a2441e7},
    {"fcmla .h by element", 1ul << 14, 0x2f401000, 0x40206800, VECTOR, 16, 0xef021fbf2e509aad},
    {"fcmla .s by element", 1ul << 14, 0x6f801000, 0x00006800, VECTOR, 32, 0x00dc5ad327138ca5},
    {"sqrdmlah, sqrdmlsh .h", 1ul << 12, 0x2e408400, 0x40000800, VECTOR, -16, 0x1029b6407b815f4d},
    {"sqrdmlah, sqrdmlsh .s", 1ul << 12, 0x2e808400, 0x40000800, VECTOR, -32, 0x7b91b5270ae287c8},
    {"sqrdmlah, sqrdmlsh h", 1ul << 12, 0x7e408400, 0x00000800, VECTOR, -16, 0xab56e2463b8f61eb},
    {"sqrdmlah, sqrdmlsh s", 1ul << 12, 0x7e808400, 0x00000800, VECTOR, -32, 0x33666a1a6a21369a},
    {"sqrdmlah, sqrdmlsh .h by element", 1ul << 12, 0x2f40d000, 0x40302800, VECTOR, -16, 0x08ca3fc72f0176f0},
    {"sqrdmlah, sqrdmlsh .s by element", 1ul << 12, 0x2f80d000, 0x40302800, VECTOR, -32, 0xbe6cd590added258},
    {"sqrdmlah, sqrdmlsh h by element", 1ul << 12, 0x7f40d000, 0x00302800, VECTOR, -16, 0xb41a07a090bbcaa1},
    {"sqrdmlah, sqrdmlsh s by element", 1ul << 12, 0x7f80d000, 0x00302800, VECTOR, -32, 0xe2a9229f30a4d2f0},
    {"half: fmov, fabs, fneg, fsqrt, frint*", HALF, 0x1ee04000, 0x00078000, UNARY, 16, 0xb8010b519dd79e60},
    {"half: fcvt*, scvtf, ucvtf, fmov", HALF, 0x1ee00000, 0x801f0000, UNARY, 16, 0xb6476fe2f3cecbbb},
    {"half: fcvtz*, scvtf, ucvtf with fixed point", HALF, 0x1ec00000, 0x801ffc00, UNARY, 16, 0x89443ea2b8f0df41},
    {"half: fmov of an immediate", HALF, 0x1ee01000, 0x001fe000, IMMEDIATE, 16, 0x21a1a44823b0d211},
    {"half: fcmp, fcmpe", HALF, 0x1ee02000, 0x00000010, COMPARE, 16, 0x163cf515a1a51971},
    {"half: fcmp, fcmpe with 0", HALF, 0x1ee02008, 0x00000010, COMPARE_ZERO, 16, 0x872046717c42a39b},
    {"half: fccmp, fccmpe", HALF, 0x1ee00400, 0x0000f01f, COMPARE, 16, 0xe7469fe6a7e82b93},
    {"half: fcsel", HALF, 0x1ee00c00, 0x0000f000, VECTOR, 16, 0xa726abb0b159ab89},
    {"half: fmul ... fnmul", HALF, 0x1ee00800, 0x0000f000, VECTOR, 16, 0x8c8c54bd62d7bfc5},
    {"half: fmadd, fmsub, fnmadd, fnmsub", HALF, 0x1fc00000, 0x0020fc00, VECTOR, 16, 0x8149962c5d54aab5},
    {"half: three vectors", HALF, 0x0e400400, 0x60803800, VECTOR, 16, 0x0bbb2090de156538},
    {"half: three scalars", HALF, 0x5e400400, 0x20803800, VECTOR, 16, 0xe332f097e73797b8},
    {"half: vector by element", HALF, 0x0f000000, 0x6030f800, VECTOR, 16, 0x631c3734fe76c78e},
    {"half: scalar by element", HALF, 0x5f000000, 0x2030f800, VECTOR, 16, 0x1409c89406ab3700},
    {"half: two vectors", HALF, 0x0e780800, 0x6081f000, UNARY, 16, 0xb7ef7f6e819fc1c0},
    {"half: two scalars", HALF, 0x5e780800, 0x2081f000, UNARY, 16, 0x0db0b9adeb70734e},
    {"half: all elements", HALF, 0x0e300800, 0x4081f000, UNARY, 16, 0xb82430e63debe302},
    {"half: pair of scalars", HALF, 0x5e300800, 0x0081f000, UNARY, 16, 0x6d3794ffef15699d},
    {"half: vector fmov of an immediate", HALF, 0x0f00fc00, 0x400703e0, IMMEDIATE, 16, 0x48e6e25b95fa12d1},
    {"half: vector fcvtz*, scvtf, ucvtf with fixed point", HALF, 0x0f10e400, 0x600f1800, UNARY, 16, 0xfcea998c6156abb5},
    {"half: scalar fcvtz*, scvtf, ucvtf with fixed point", HALF, 0x5f10e400, 0x200f1800, UNARY, 16, 0x5c5ab990465b5770},
    {"fmlal, fmlsl", 1ul << 23, 0x0e20ec00, 0x40800000, VECTOR, MIXED, 0x51e5564d4e187e08},
    {"fmlal2, fmlsl2", 1ul << 23, 0x2e20cc00, 0x40800000, VECTOR, MIXED, 0x2a99d3252fbbac4f},
    {"fmlal, fmlsl by element", 1ul << 23, 0x0f800000, 0x40304800, VECTOR, MIXED, 0x89e622b3091f3ad1},
    {"fmlal2, fmlsl2 by element", 1ul << 23, 0x2f808000, 0x40304800, VECTOR, MIXED, 0xd92ea2cbbc8f86eb},
    {"aese, aesd", 1ul << 3, 0x4e284800, 0x00001000, UNARY, 0, 0xc598e88d02bf9945},
    {"aesmc, aesimc", 1ul << 3, 0x4e286800, 0x00001000, UNARY, 0, 0xce09f3c67bae2e39},
    {"pmull, pmull2", 1ul << 4, 0x0ee0e000, 0x40000000, VECTOR, 0, 0xe3d3d6433f828152},
    {"sha1c, sha1p, sha1m, sha1su0", 1ul << 5, 0x5e000000, 0x00003000, VECTOR, 0, 0x4713fac2c01810ee},
    {"sha1h, sha1su1", 1ul << 5, 0x5e280800, 0x00001000, UNARY, 0, 0x278c2edb1ef9388c},
    {"sha256h, sha256h2", 1ul << 6, 0x5e004000, 0x00001000, VECTOR, 0, 0x9d374a147a686101},
    {"sha256su0", 1ul << 6, 0x5e282800, 0, UNARY, 0, 0x50c2119f7b05350d},
    {"sha256su1", 1ul << 6, 0x5e006000, 0, VECTOR, 0, 0x7ebea95bb1697077},
    {"sha512h, sha512h2", 1ul << 21, 0xce608000, 0x00000400, VECTOR, 0, 0xbbc572c0385658b9},
    {"sha512su0", 1ul << 21, 0xcec08000, 0, UNARY, 0, 0x6161e9e3ed1a23bc},
    {"sha512su1", 1ul << 21, 0xce608800, 0, VECTOR, 0, 0x0e6510115eb05577},
    {"crc32b, crc32h, crc32cb, crc32ch", 1ul << 7, 0x1ac04000, 0x00001400, VECTOR, 0, 0xe99dca82a06c9bb5},
    {"crc32w, crc32cw", 1ul << 7, 0x1ac04800, 0x00001000, VECTOR, 0, 0xa563e18b3255726f},
    {"crc32x, crc32cx", 1ul << 7, 0x9ac04c00, 0x00001000, VECTOR, 0, 0x0518048275a56e76},
    {"frint32*, frint64* s", SECOND(1ul << 8), 0x1e284000, 0x00018000, UNARY, 32, 0xba2fc0b7145c32cc},
    {"frint32*, frint64* d", SECOND(1ul << 8), 0x1e684000, 0x00018000, UNARY, 64, 0xa7080e147d7a256d},
    {"frint32*, frint64* .s", SECOND(1ul << 8), 0x0e21e800, 0x60001000, UNARY, 32, 0x59f318de8328119e},
    {"frint32*, frint64* .d", SECOND(1ul << 8), 0x4e61e800, 0x20001000, UNARY, 64, 0x0627b0956a06b5f7},
    {"cfinv", 1ul << 27, 0xd500401f, 0, NO_REGISTERS, 0, 0xf7dca90f684f2180},
    {"axflag, xaflag", SECOND(1ul << 7), 0xd500401f, 0x00000060, NO_REGISTERS, 0, 0x4f2bdeb95eae0e8d},
    {"rmif", 1ul << 27, 0xba000400, 0x001f800f, COMPARE_ZERO, 0, 0x35fa8c9790055d03},
    {"setf8, setf16", 1ul << 27, 0x3a00080d, 0x00004000, COMPARE_ZERO, 0, 0x67c0791605693286},
    {"sb", 1ul << 29, 0xd50330ff, 0, NO_REGISTERS, 0, 0xc0ea63e2071cac5c},
    /* LOR has no bit of its own: ARMv8.1, which LSE has too, requires it. */
    {"stllr, ldlar", 1ul << 8, 0x089f7c00, 0xc0400000, LOAD, 0, 0},
};

#define MEMORY 1024 /* the accesses are in the middle of it */
static _Alignas(16) unsigned char memory[MEMORY], before[MEMORY], emulated[MEMORY];

static uint64_t checksum;

static void hash(const void* data, size_t size) {
  const unsigned char* p = data;

  while (size--)
    checksum = (checksum ^ *p++) * 0x100000001b3;
}

static uint32_t random_insn(const struct group* g) {
  uint32_t insn;

  do
    insn = g->insn | ((uint32_t)random64() & g->random);
  while (a64_decode(insn) == A64_UNKNOWN);
  return insn;
}

static int check(const struct group* g, int only_emulation) {
  uint32_t insn = random_insn(g);
  unsigned rd = random_reg(), rn = random_reg(), rm = random_reg();
  unsigned size = insn >> 30, bytes = 1u << size;
  struct regs start, cpu, emu;
  uint32_t fpsr, fpcr;
  uint64_t pstate;
  struct mrun_state s = {.x = emu.x, .v = emu.v, .fpsr = &fpsr, .fpcr = &fpcr, .pstate = &pstate};

  for (int i = 0; i < 32; i++) {
    start.x[i] = g->lanes == 16 ? random_integer() : random_value();
    int lanes = g->lanes != MIXED ? g->lanes : below(2) ? 16 : 32;

    start.v[i][0] = random_vector(lanes);
    start.v[i][1] = random_vector(lanes);
  }
  start.host_sp = start.host_fpcr = 0;
  /* RMode, FZ, DN and FZ16 (RES0 without FP16). FPSR starts with some of its cumulative bits. */
  start.fpcr = random64() & (0xf << 22 | 1 << 19);
  start.fpsr = below(4) ? 0 : random64() & 0x0800009f;
  start.nzcv = random64() & 0xf0000000;
  for (int i = 0; i < MEMORY && g->operands < VECTOR; i += 8) {
    uint64_t value = random_value();

    memcpy(memory + i, &value, 8);
  }

  if (g->operands == CASP) {
    rd &= ~1u, rm &= ~1u;
    rd = rd == 28 ? 26 : rd, rm = rm == 28 ? 26 : rm;
    bytes = size & 1 ? 16 : 8;
  }

  if (g->operands < VECTOR) {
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

  if (g->operands < COMPARE || g->operands == IMMEDIATE)
    insn |= rd;
  if (g->operands != IMMEDIATE && g->operands != NO_REGISTERS)
    insn |= rn << 5;
  if (g->operands == ATOMIC || g->operands == CAS || g->operands == CASP || g->operands == VECTOR ||
      g->operands == COMPARE)
    insn |= rm << 16;

  memcpy(before, memory, MEMORY);
  emu = start;
  fpsr = (uint32_t)start.fpsr;
  fpcr = (uint32_t)start.fpcr;
  pstate = start.nzcv;
  enum mrun_result result = emulate_insn(insn, &s);
  if (only_emulation) {
    hash(emu.x, 31 * sizeof emu.x[0]); /* x[31] is an address */
    hash(emu.v, sizeof emu.v);
    hash(&fpsr, sizeof fpsr);
    hash(&pstate, sizeof pstate);
    return result != MRUN_DONE;
  }
  memcpy(emulated, memory, MEMORY);
  memcpy(memory, before, MEMORY);
  cpu = start;
  run_insn(insn, &cpu);

  /* A CPU without FP16 does not keep FZ16, which the instructions that it has ignore anyway. */
  const uint32_t kept = cpu_has(HALF) ? fpcr : fpcr & ~(1u << 19);

  if (result == MRUN_DONE && !memcmp(cpu.x, emu.x, sizeof cpu.x) && !memcmp(cpu.v, emu.v, sizeof cpu.v) &&
      !memcmp(memory, emulated, MEMORY) && cpu.fpsr == fpsr && cpu.fpcr == kept && cpu.nzcv == pstate)
    return 0;

  printf("%s: 0x%08x: result %d\n", g->name, (unsigned)insn, (int)result);
  printf("  FPCR %#llx, FPSR before %#llx, NZCV before %#llx\n", (unsigned long long)start.fpcr,
         (unsigned long long)start.fpsr, (unsigned long long)start.nzcv);
  if (cpu.fpsr != fpsr || cpu.nzcv != pstate || cpu.fpcr != fpcr)
    printf("  FPSR %#x, CPU %#llx; NZCV %#llx, CPU %#llx\n", (unsigned)fpsr, (unsigned long long)cpu.fpsr,
           (unsigned long long)pstate, (unsigned long long)cpu.nzcv);
  printf("  operands: v%u = %#llx %#llx, v%u = %#llx %#llx, v%u = %#llx %#llx\n", rn,
         (unsigned long long)start.v[rn][0], (unsigned long long)start.v[rn][1], rm, (unsigned long long)start.v[rm][0],
         (unsigned long long)start.v[rm][1], rd, (unsigned long long)start.v[rd][0],
         (unsigned long long)start.v[rd][1]);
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

/* All instructions of a group with one operand in half precision, see --all above. Returns the number of failures. */
static int check_all(const struct group* g, unsigned step) {
  int failed = 0;
  uint32_t bits = 0;

  do {
    uint32_t insn = g->insn | bits | 1 << 5 | (g->operands == UNARY ? 2 : 0); /* from v1 or x1 to v2 or x2 */
    unsigned count = insn >> 28 & 1 ? 1 : 8;

    bits = (bits - g->random) & g->random; /* the next combination of the free bits */
    if (a64_decode(insn) == A64_UNKNOWN)
      continue;

    for (unsigned mode = 0; mode < 16; mode++)
      for (unsigned value = 0; value < 0x10000; value += step * count) {
        struct regs cpu = {0}, emu;
        uint32_t fpsr = 0, fpcr = (mode & 3) << 22 | (mode >> 2 & 1) << 19 | (mode >> 3) << 25;
        uint64_t pstate = 0;
        struct mrun_state s = {.x = emu.x, .v = emu.v, .fpsr = &fpsr, .fpcr = &fpcr, .pstate = &pstate};

        cpu.x[1] = (uint64_t)(int16_t)value << value % 47;
        cpu.x[31] = (uint64_t)memory + MEMORY / 2;
        cpu.fpcr = fpcr;
        for (unsigned i = 0; i < 8; i++)
          cpu.v[1][i / 4] |= (uint64_t)((value + i * step) & 0xffff) << i % 4 * 16;
        emu = cpu;
        enum mrun_result result = emulate_insn(insn, &s);
        run_insn(insn, &cpu);

        if (result == MRUN_DONE && !memcmp(cpu.v, emu.v, sizeof cpu.v) && !memcmp(cpu.x, emu.x, sizeof cpu.x) &&
            cpu.fpsr == fpsr && cpu.nzcv == pstate)
          continue;
        if (failed++ < 5)
          printf("%s: 0x%08x, FPCR %#x, value %#x: v2 %#llx %#llx, x2 %#llx, FPSR %#x, NZCV %#llx\n"
                 "  CPU: v2 %#llx %#llx, x2 %#llx, FPSR %#x, NZCV %#llx\n",
                 g->name, (unsigned)insn, (unsigned)fpcr, value, (unsigned long long)emu.v[2][0],
                 (unsigned long long)emu.v[2][1], (unsigned long long)emu.x[2], (unsigned)fpsr,
                 (unsigned long long)pstate, (unsigned long long)cpu.v[2][0], (unsigned long long)cpu.v[2][1],
                 (unsigned long long)cpu.x[2], (unsigned)cpu.fpsr, (unsigned long long)cpu.nzcv);
      }
  } while (bits);

  return failed;
}

/* check_state() */

static sigjmp_buf native_fault;
static volatile struct {
  uint64_t address, syndrome;
  int code;
} fault;

/* As faults.c: a fault of an access of the emulation returns MRUN_FAULT. Another one is of an instruction of the
 * CPU. */
static void on_fault(int sig, siginfo_t* info, void* context) {
  mcontext_t* m = &((ucontext_t*)context)->uc_mcontext;

  (void)sig;
  fault.address = (uint64_t)info->si_addr;
  fault.code = info->si_code;
  fault.syndrome = 0;
  for (const struct _aarch64_ctx* c = (const void*)m->__reserved; c->magic; c = (const void*)((const char*)c + c->size))
    if (c->magic == ESR_MAGIC)
      fault.syndrome = ((const struct esr_context*)c)->esr & 0x40; /* a write */
  if (m->pc >= (uint64_t)access_begin && m->pc < (uint64_t)access_end) {
    m->pc = (uint64_t)access_failed;
    return;
  }
  siglongjmp(native_fault, 1);
}

static int state_failed;

static void expect(const char* what, uint64_t got, uint64_t want) {
  if (got == want)
    return;
  printf("%s: %#llx, expected %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
  state_failed = 1;
}

/* msr and mrs of DIT or SSBS. BIT is the bit of PSTATE, IMMEDIATE the msr with #0, WRITE and READ the msr and mrs of x3.
 * With the CPU's register when it has one: NATIVE writes a value to it and reads it back. */
static void check_pstate_bit(const char* name, uint32_t bit, uint32_t immediate, uint32_t write, uint32_t read,
                             uint64_t (*native)(uint64_t), uint64_t (*native_immediate)(int)) {
  uint64_t x[32] = {0}, pstate = 0;
  uint32_t bits = ~bit & 0x01001000; /* the other one stays */
  struct mrun_state s = {.x = x, .pstate = &pstate, .bits = &bits};

  for (int on = 1; on >= 0; on--) {
    expect(name, emulate_insn(immediate | (uint32_t)on << 8 | 0, &s), MRUN_DONE);
    expect(name, bits, (~bit & 0x01001000) | (on ? bit : 0));
    expect(name, emulate_insn(read, &s), MRUN_DONE);
    expect(name, x[3], on ? bit : 0);
    if (native)
      expect(name, native_immediate(on), x[3]);

    x[3] = on ? ~0ull : ~(uint64_t)bit;
    if (native)
      expect(name, native(x[3]), x[3] & bit);
    expect(name, emulate_insn(write, &s), MRUN_DONE);
    expect(name, bits & bit, on ? bit : 0);
  }
}

#define PSTATE_REGISTER(name, reg, imm)                                                                               \
  static uint64_t native_##name(uint64_t value) {                                                                     \
    __asm__ volatile(".arch armv8.5-a+ssbs\n\tmsr " reg ", %0\n\tmrs %0, " reg : "+r"(value));                        \
    return value;                                                                                                     \
  }                                                                                                                   \
  static uint64_t native_##name##_immediate(int on) {                                                                 \
    uint64_t value;                                                                                                   \
                                                                                                                      \
    if (on)                                                                                                           \
      __asm__ volatile(".arch armv8.5-a+ssbs\n\tmsr " imm ", #1\n\tmrs %0, " reg : "=r"(value));                      \
    else                                                                                                              \
      __asm__ volatile(".arch armv8.5-a+ssbs\n\tmsr " imm ", #0\n\tmrs %0, " reg : "=r"(value));                      \
    return value;                                                                                                     \
  }
PSTATE_REGISTER(dit, "S3_3_C4_C2_5", "DIT")
PSTATE_REGISTER(ssbs, "S3_3_C4_C2_6", "SSBS")

static void check_pointer_authentication(void) {
  static uint64_t data[4] = {11, 22, 33, 44};
  uint64_t x[32] = {0}, pstate = 0, pc = 0x1000;
  struct mrun_state s = {.x = x, .pstate = &pstate, .pc = &pc};
  static const struct {
    uint32_t insn;
    unsigned from;
    int link;
  } branches[] = {{0xd65f0bff, 30, 0} /* retaa */,        {0xd65f0fff, 30, 0} /* retab */,
                  {0xd61f083f, 1, 0} /* braaz x1 */,      {0xd71f0822, 1, 0} /* braa x1, x2 */,
                  {0xd63f0c7f, 3, 1} /* blrabz x3 */,     {0xd73f0c3f, 1, 1} /* blrab x1, sp */,
                  {0xd73f0bc2, 30, 1} /* blraa x30, x2 */};

  for (unsigned i = 0; i < sizeof branches / sizeof branches[0]; i++) {
    for (int r = 0; r < 31; r++)
      x[r] = 0x2000 + 16u * (unsigned)r;
    pc = 0x1000;
    expect("pauth: branch", emulate_insn(branches[i].insn, &s), MRUN_JUMP);
    expect("pauth: target", pc, 0x2000 + 16 * branches[i].from);
    expect("pauth: link", x[30], branches[i].link ? 0x1004 : 0x2000 + 16 * 30);
  }

  x[2] = (uint64_t)&data[3];
  expect("ldraa x1, [x2, #-8]", emulate_insn(0xf87ff441, &s), MRUN_DONE);
  expect("ldraa: value", x[1], 33);
  expect("ldraa: base", x[2], (uint64_t)&data[3]);
  x[2] = (uint64_t)&data[0];
  expect("ldrab x1, [x2, #8]!", emulate_insn(0xf8a01c41, &s), MRUN_DONE);
  expect("ldrab: value", x[1], 22);
  expect("ldrab: base", x[2], (uint64_t)&data[1]);
  x[31] = (uint64_t)data + 8;
  expect("ldraa x1, [sp] unaligned sp", emulate_insn(0xf82007e1, &s), MRUN_SP_ALIGN);
  x[2] = 8;
  expect("ldraa of a bad address", emulate_insn(0xf8200441, &s), MRUN_FAULT);
  expect("ldraa: value after the fault", x[1], 22);

  x[1] = 0x1234567890, x[2] = 7;
  expect("pacia x1, x2", emulate_insn(0xdac10041, &s), MRUN_DONE);
  expect("autdzb x1", emulate_insn(0xdac13fe1, &s), MRUN_DONE);
  expect("xpaci x1", emulate_insn(0xdac143e1, &s), MRUN_DONE);
  expect("pauth: pointer", x[1], 0x1234567890);
  expect("pacga x1, x2, x2", emulate_insn(0x9ac23041, &s), MRUN_DONE);
  expect("pacga: code", x[1], 0);
}

/* frint32z and frint32x of doubles at the ends of the range of a 32-bit integer, with the exception bits of FPSR. */
static void check_round_limits(void) {
  static const struct {
    double value;
    unsigned rounding; /* RMode of FPCR for frint32x; 3 is what frint32z does */
    double result;
    uint32_t fpsr;
  } cases[] = {
      {-2147483648.0, 0, -2147483648.0, 0},      {-2147483648.5, 0, -2147483648.0, 0x10},
      {-2147483648.75, 0, -2147483648.0, 1},     {-2147483648.75, 1, -2147483648.0, 0x10},
      {-2147483648.25, 2, -2147483648.0, 1},     {-2147483648.75, 3, -2147483648.0, 0x10},
      {-2147483649.0, 3, -2147483648.0, 1},      {2147483647.25, 0, 2147483647.0, 0x10},
      {2147483647.5, 0, -2147483648.0, 1},       {2147483647.75, 3, 2147483647.0, 0x10},
      {2147483648.0, 3, -2147483648.0, 1},
  };

  for (unsigned i = 0; i < 2 * (sizeof cases / sizeof cases[0]); i++) {
    const unsigned k = i / 2;
    const uint32_t insn = i % 2 ? 0x1e684022 : 0x1e68c022; /* frint32z, frint32x d2, d1 */
    struct regs cpu = {0}, emu;
    uint32_t fpsr = 0, fpcr = cases[k].rounding << 22;
    uint64_t pstate = 0, result;
    struct mrun_state s = {.x = emu.x, .v = emu.v, .fpsr = &fpsr, .fpcr = &fpcr, .pstate = &pstate};

    if (i % 2 && cases[k].rounding != 3)
      continue;
    memcpy(&cpu.v[1][0], &cases[k].value, 8);
    memcpy(&result, &cases[k].result, 8);
    cpu.x[31] = (uint64_t)memory + MEMORY / 2;
    cpu.fpcr = fpcr;
    emu = cpu;
    expect("frint32 at the limit", emulate_insn(insn, &s), MRUN_DONE);
    expect("frint32 at the limit: result", emu.v[2][0], result);
    expect("frint32 at the limit: FPSR", fpsr, cases[k].fpsr);
    if (cpu_has(SECOND(1ul << 8))) {
      run_insn(insn, &cpu);
      expect("frint32 at the limit: result of the CPU", cpu.v[2][0], result);
      expect("frint32 at the limit: FPSR of the CPU", cpu.fpsr, cases[k].fpsr);
    }
  }
}

static int dc_cvac_faults(uint64_t address) {
  if (sigsetjmp(native_fault, 1))
    return 1;
  __asm__ volatile("dc cvac, %0" : : "r"(address) : "memory");
  return 0;
}

/* dc cvap and dc cvadp of x1: they fault where dc cvac does, and as the CPU's own when it has them. */
static void check_cache_clean(const char* name, uint32_t insn, unsigned long hwcap, void (*native)(uint64_t)) {
  uint64_t x[32] = {0}, pstate = 0;
  struct mrun_state s = {.x = x, .pstate = &pstate};
  char* page = mmap(0, 8192, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

  munmap(page + 4096, 4096);
  x[1] = (uint64_t)page + 100; /* clean needs no permission to write */
  expect(name, emulate_insn(insn, &s), MRUN_DONE);
  x[1] = (uint64_t)page + 4096 + 100;
  if (!dc_cvac_faults(x[1])) { /* QEMU */
    printf("%s: dc cvac of a bad address does not fault here: not checked\n", name);
    munmap(page, 4096);
    return;
  }
  expect(name, emulate_insn(insn, &s), MRUN_FAULT);
  expect(name, fault.address, x[1]);
  if (cpu_has(hwcap)) {
    uint64_t syndrome = fault.syndrome;
    int code = fault.code;

    if (!sigsetjmp(native_fault, 1)) {
      native(x[1]);
      expect("no fault of the CPU", 0, 1);
    }
    expect("si_addr of the CPU", fault.address, x[1]);
    expect("si_code of the CPU", (uint64_t)fault.code, (uint64_t)code);
    expect("write bit of the CPU", fault.syndrome, syndrome);
  }
  munmap(page, 4096);
}

static void native_cvap(uint64_t address) {
  __asm__ volatile(".arch armv8.2-a\n\tsys #3, c7, c12, #1, %0" : : "r"(address) : "memory");
}

static void native_cvadp(uint64_t address) {
  __asm__ volatile(".arch armv8.5-a\n\tsys #3, c7, c13, #1, %0" : : "r"(address) : "memory");
}

static int check_state(void) {
  struct sigaction sa = {.sa_sigaction = on_fault, .sa_flags = SA_SIGINFO};
  uint64_t x[32] = {0}, pstate = 0;
  struct mrun_state s = {.x = x, .pstate = &pstate};

  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
  check_pstate_bit("DIT", 1u << 24, 0xd503405f, 0xd51b42a3, 0xd53b42a3, cpu_has(1ul << 24) ? native_dit : 0,
                   native_dit_immediate);
  check_pstate_bit("SSBS", 1u << 12, 0xd503403f, 0xd51b42c3, 0xd53b42c3, cpu_has(1ul << 28) ? native_ssbs : 0,
                   native_ssbs_immediate);
  check_pointer_authentication();
  check_round_limits();
  check_cache_clean("dc cvap", 0xd50b7c21, 1ul << 16, native_cvap);
  check_cache_clean("dc cvadp", 0xd50b7d21, SECOND(1ul << 0), native_cvadp);
  expect("cfp rctx", emulate_insn(0xd50b7381, &s), MRUN_DONE);
  expect("dvp rctx", emulate_insn(0xd50b73a1, &s), MRUN_DONE);
  expect("cpp rctx", emulate_insn(0xd50b73e1, &s), MRUN_DONE);
  printf("state: %s%s%s%s%s\n", state_failed ? "FAILED" : "ok", cpu_has(1ul << 24) ? "" : ", DIT not on the CPU",
         cpu_has(1ul << 28) ? "" : ", SSBS not on the CPU", cpu_has(1ul << 16) ? "" : ", dc cvap not on the CPU",
         cpu_has(SECOND(1ul)) ? "" : ", dc cvadp not on the CPU");
  return state_failed;
}

int main(int argc, char** argv) {
  const int only_emulation = argc > 1 && !strcmp(argv[1], "--checksum");
  argc -= only_emulation, argv += only_emulation;
  const int all = argc > 1 && !strcmp(argv[1], "--all");
  argc -= all, argv += all;
  const int n = argc > 1 ? atoi(argv[1]) : all ? 1 : only_emulation ? CHECKSUM_RUNS : 100000;
  const char* filter = argc > 2 ? argv[2] : "";
  int failed = 0, used = 0;

  code = mmap(0, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (code == MAP_FAILED) {
    perror("mmap");
    return 1;
  }
  memcpy(code, run_insn_begin, (size_t)(run_insn_end - run_insn_begin));
  __builtin___clear_cache(code, code + 4096);

  for (unsigned i = 0; i < sizeof groups / sizeof groups[0]; i++) {
    int bad = 0;

    if (!strstr(groups[i].name, filter) || (only_emulation && groups[i].operands < VECTOR))
      continue;
    if (all && (groups[i].lanes != 16 || (groups[i].operands != UNARY && groups[i].operands != COMPARE_ZERO)))
      continue;
    used++;
    if (!only_emulation && !cpu_has(groups[i].hwcap)) {
      printf("%s: skipped, the CPU lacks it\n", groups[i].name);
      continue;
    }

    if (all) {
      bad = check_all(&groups[i], (unsigned)n);
      printf("%s: all values: %s\n", groups[i].name, bad ? "FAILED" : "ok");
      failed |= bad;
      continue;
    }

    /* The same operands for a group on every host, whatever else runs. */
    seed = 0x9e3779b97f4a7c15;
    for (const char* c = groups[i].name; *c; c++)
      seed = (seed ^ (unsigned char)*c) * 0x100000001b3;
    checksum = 0xcbf29ce484222325;

    for (int k = 0; k < n && bad < 3; k++)
      bad += check(&groups[i], only_emulation);
    if (only_emulation && !bad) {
      bad = n == CHECKSUM_RUNS && checksum != groups[i].checksum;
      printf("%s: %016llx%s\n", groups[i].name, (unsigned long long)checksum, bad ? ": FAILED" : "");
    } else {
      printf("%s: %s\n", groups[i].name, bad ? "FAILED" : "ok");
    }
    failed |= bad;
  }

  /* Without the CPU's instructions, the parts that compare with them are left out. */
  if (!all && !only_emulation && strstr("state", filter)) {
    used++;
    failed |= check_state();
  }

  if (!used) {
    printf("no group \"%s\"\n", filter);
    return 1;
  }

  return failed != 0;
}
