/* Instructions of LSE, RCpc, RCpc2, SHA3, DotProd, RDM, FP16, FHM, FCMA and JSCVT, which Clang uses for the Apple M1. A
   CPU without them raises SIGILL, and macho-run --native emulates them: the results are in the right registers, the others
   and the flags keep their values, and the program goes on behind the instruction. tests/native-emulate/ has the tests
   of the results. */
#include <arm_neon.h>
#include <stdint.h>
#include <stdio.h>

#define M1 __attribute__((noinline, target("lse,rcpc,rcpc-immo,sha3,dotprod")))

/* A pointer of arm64_32 has 32 bits, the base register 64. */
#define ADDR(p) "r"((uint64_t) (uintptr_t) (p))

static int failed;

static void check(const char *what, uint64_t got, uint64_t want)
{
  if (got != want) {
    printf("%s: %#llx, expected %#llx\n", what, (unsigned long long) got, (unsigned long long) want);
    failed = 1;
  }
}

M1 static void lse(void)
{
  uint64_t a = 40, old;
  uint32_t w = 7, seen = 7;
  uint8_t b = 0x80;
  uint64_t flags;
  _Alignas(16) uint64_t pair[2] = { 1, 2 };

  __asm__ volatile("ldaddal %2, %0, [%1]" : "=r"(old) : ADDR(&a), "r"(2ull) : "memory");
  check("ldadd", old, 40);
  check("ldadd, memory", a, 42);
  __asm__ volatile("ldsmaxb %w2, %w0, [%1]" : "=r"(old) : ADDR(&b), "r"(1) : "memory");
  check("ldsmaxb", old, 0x80);
  check("ldsmaxb, memory", b, 1);
  __asm__ volatile("swpa %w2, %w0, [%1]" : "=r"(old) : ADDR(&w), "r"(9) : "memory");
  check("swp", old, 7);
  __asm__ volatile("casl %w0, %w2, [%1]" : "+r"(seen) : ADDR(&w), "r"(11) : "memory");
  check("cas, different", seen, 9);
  __asm__ volatile("casl %w0, %w2, [%1]" : "+r"(seen) : ADDR(&w), "r"(11) : "memory");
  check("cas, memory", w, 11);

  register uint64_t x2 __asm__("x2") = 1;
  register uint64_t x3 __asm__("x3") = 2;
  register uint64_t x4 __asm__("x4") = 3;
  register uint64_t x5 __asm__("x5") = 4;
  __asm__ volatile("caspal x2, x3, x4, x5, [%4]" : "+r"(x2), "+r"(x3) : "r"(x4), "r"(x5), ADDR(pair) : "memory");
  check("casp", x2 << 8 | x3, 0x102);
  check("casp, memory", pair[0] << 8 | pair[1], 0x304);

  __asm__ volatile("cmp %1, #0\n\tldadd %1, xzr, [%2]\n\tmrs %0, nzcv" : "=r"(flags) : "r"(-1ll), ADDR(&a)
                   : "memory", "cc");
  check("flags", flags >> 28, 10); /* N and C */
  check("ldadd, xzr", a, 41);

  /* sp as the base, and an instruction that is run often */
  __asm__ volatile("str xzr, [sp, #-16]!\n\tmov x9, #1000\n1:\n\tldadd x9, x10, [sp]\n\tsub x9, x9, #1\n\t"
                   "cbnz x9, 1b\n\tldr %0, [sp], #16" : "=r"(old) : : "x9", "x10", "memory");
  check("ldadd, sp", old, 500500);
}

M1 static void rcpc(void)
{
  _Alignas(8) uint8_t m[16] = { 1, 2, 3, 0x84, 5, 6, 7, 0x88, 0, 0, 0, 0, 0xff };
  uint64_t v;

  __asm__ volatile("ldapr %0, [%1]" : "=r"(v) : ADDR(m) : "memory");
  check("ldapr", v, 0x8807060584030201);
  __asm__ volatile("ldaprb %w0, [%1]" : "=r"(v) : ADDR(m + 3) : "memory");
  check("ldaprb", v, 0x84);
  __asm__ volatile("ldapur %w0, [%1, #-4]" : "=r"(v) : ADDR(m + 8) : "memory");
  check("ldapur", v, 0x88070605);
  __asm__ volatile("ldapursh %w0, [%1, #2]" : "=r"(v) : ADDR(m) : "memory");
  check("ldapursh, w", v, 0xffff8403);
  __asm__ volatile("ldapursw %0, [%1, #4]" : "=r"(v) : ADDR(m) : "memory");
  check("ldapursw", v, 0xffffffff88070605);
  __asm__ volatile("stlurh %w0, [%1, #12]" : : "r"(0x12345), ADDR(m) : "memory");
  check("stlurh", m[11] | m[12] << 8 | m[13] << 16 | m[14] << 24, 0x234500);
}

M1 static void vectors(void)
{
  uint64x2_t a = { 0x0123456789abcdef, 0xfedcba9876543210 }, b = { 0xff00ff00ff00ff00, 0x8000000000000001 };
  uint64x2_t c = { 0x0f0f0f0f0f0f0f0f, 1 }, r;
  uint32x4_t sum = { 1, 2, 3, 4 };
  uint64_t fpcr, seen;

  /* The vector registers are behind FPSR and FPCR in the signal frame. */
  __asm__ volatile("mrs %0, fpcr\n\tmsr fpcr, %1" : "=&r"(fpcr) : "r"(1ull << 24));
  __asm__ volatile("eor3 %0.16b, %1.16b, %2.16b, %3.16b" : "=w"(r) : "w"(a), "w"(b), "w"(c));
  check("eor3", vgetq_lane_u64(r, 0), 0x0123456789abcdef ^ 0xff00ff00ff00ff00 ^ 0x0f0f0f0f0f0f0f0f);
  check("eor3, upper half", vgetq_lane_u64(r, 1), 0xfedcba9876543210 ^ 0x8000000000000001 ^ 1);
  __asm__ volatile("bcax %0.16b, %1.16b, %2.16b, %3.16b" : "=w"(r) : "w"(a), "w"(b), "w"(c));
  check("bcax", vgetq_lane_u64(r, 0), 0x0123456789abcdef ^ 0xf000f000f000f000);
  __asm__ volatile("rax1 %0.2d, %1.2d, %2.2d" : "=w"(r) : "w"(a), "w"(b));
  check("rax1", vgetq_lane_u64(r, 1), 0xfedcba9876543210 ^ 3);
  __asm__ volatile("xar %0.2d, %1.2d, %2.2d, #4" : "=w"(r) : "w"(a), "w"(vdupq_n_u64(0)));
  check("xar", vgetq_lane_u64(r, 0), 0xf0123456789abcde);
  __asm__ volatile("udot %0.4s, %1.16b, %2.16b" : "+w"(sum) : "w"(vdupq_n_u8(200)), "w"(vdupq_n_u8(3)));
  check("udot", vgetq_lane_u32(sum, 3), 2404);
  __asm__ volatile("sdot %0.2s, %1.8b, %2.4b[1]" : "+w"(sum) : "w"(vdupq_n_s8(-2)), "w"(vdupq_n_s8(5)));
  check("sdot", vgetq_lane_u32(sum, 0), 2401 - 40);
  check("sdot, upper half", vgetq_lane_u32(sum, 3), 0);
  __asm__ volatile("mrs %0, fpcr\n\tmsr fpcr, %1" : "=&r"(seen) : "r"(fpcr));
  check("fpcr", seen, 1 << 24);
}

#define JS __attribute__((noinline, target("jsconv")))

/* fjcvtzs sets the flags and, in FPSR, cumulative bits. The FPU of the handler must not change what the program has. */
JS static void jscvt(void)
{
  static const struct {
    double value;
    uint32_t result;
    unsigned flags, fpsr; /* NZCV; IOC 1, IXC 0x10 */
  } cases[] = {
    { 42, 42, 4, 0 }, { -1.5, 0xffffffff, 0, 0x10 }, { -0.0, 0, 0, 0 }, { 4294967301.0, 5, 0, 1 },
    { -2147483648.0, 0x80000000, 4, 0 }, { 2147483648.0, 0x80000000, 0, 1 }, { 1.0 / 0.0, 0, 0, 1 },
  };

  for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    register double d8 __asm__("d8") = cases[i].value;
    uint64_t result = ~0ull, flags, fpsr, kept, x = 0x1234567890abcdef;

    __asm__ volatile("msr fpsr, xzr\n\tmsr nzcv, %6\n\tfjcvtzs %w0, %d4\n\tmrs %1, nzcv\n\tmrs %2, fpsr\n\t"
                     "fmov %3, %d4" : "=r"(result), "=r"(flags), "=r"(fpsr), "=r"(kept), "+w"(d8), "+r"(x)
                     : "r"(0xf0000000ull) : "cc");
    check("fjcvtzs", result, cases[i].result);
    check("fjcvtzs, flags", flags >> 28, cases[i].flags);
    check("fjcvtzs, fpsr", fpsr, cases[i].fpsr);
    double d = cases[i].value;
    uint64_t bits;
    __builtin_memcpy(&bits, &d, 8);
    check("fjcvtzs, source", kept, bits);
    check("fjcvtzs, other register", x, 0x1234567890abcdef);
  }
}

#define RDM __attribute__((noinline, target("rdm")))

/* QC of FPSR (bit 27) records that sqrdmlah and sqrdmlsh saturated. */
RDM static void rdm(void)
{
  int16x4_t d = { 100, 32767, -32768, 0 }, n = { 16384, 32767, 32767, -32768 }, m = { 4, 32767, 32767, -32768 };
  uint64_t fpsr;

  __asm__ volatile("msr fpsr, xzr\n\tsqrdmlah %0.4h, %2.4h, %3.4h\n\tmrs %1, fpsr" : "+w"(d), "=r"(fpsr)
                   : "w"(n), "w"(m));
  check("sqrdmlah", vget_lane_u64(vreinterpret_u64_s16(d), 0), 0x7ffffffe7fff0066);
  check("sqrdmlah, fpsr", fpsr, 1 << 27);
  int32x2_t e = { 10, -10 };
  __asm__ volatile("msr fpsr, xzr\n\tsqrdmlsh %0.2s, %2.2s, %3.s[1]\n\tmrs %1, fpsr" : "+w"(e), "=r"(fpsr)
                   : "w"(vdup_n_s32(1 << 30)), "w"(vcombine_s32((int32x2_t) { 0, 6 }, (int32x2_t) { 0, 0 })));
  check("sqrdmlsh", vget_lane_u64(vreinterpret_u64_s32(e), 0), 0xfffffff300000007);
  check("sqrdmlsh, fpsr", fpsr, 0);
}

#define FCMA __attribute__((noinline, target("complxnum")))

#define ALL_VECTORS(op) \
  op "1 {v0.2d-v3.2d}, [%0], #64\n\t" op "1 {v4.2d-v7.2d}, [%0], #64\n\t" op "1 {v8.2d-v11.2d}, [%0], #64\n\t" \
  op "1 {v12.2d-v15.2d}, [%0], #64\n\t" op "1 {v16.2d-v19.2d}, [%0], #64\n\t" op "1 {v20.2d-v23.2d}, [%0], #64\n\t" \
  op "1 {v24.2d-v27.2d}, [%0], #64\n\t" op "1 {v28.2d-v31.2d}, [%0], #64\n\t"

/* The handler computes these with the FPU: with the FPCR of the program, here towards zero and with FZ, and the program
 * keeps its FPCR and its vector registers. */
FCMA static void fcma(void)
{
  static uint64_t in[32][2], out[32][2];
  const float d[4] = { 1, 10, 20, 1 }, n[4] = { 0, 1, 0, 2 }, m[4] = { 4, -3 * 0x1p-25f, 3, 5 };
  const uint64_t rounding = 0x1c00000; /* RZ and FZ */
  uint64_t fpcr, seen, fpsr, *p = &in[0][0], *q = &out[0][0];

  for (unsigned i = 0; i < 32; i++)
    in[i][0] = in[i][1] = 0x0101010101010101 * (i + 1);
  __builtin_memcpy(in[0], d, sizeof d);
  __builtin_memcpy(in[1], n, sizeof n);
  __builtin_memcpy(in[2], m, sizeof m);

  __asm__ volatile(ALL_VECTORS("ld") "mrs %2, fpcr\n\tmsr fpcr, %5\n\tmsr fpsr, xzr\n\t"
                   "fcmla v0.4s, v1.4s, v2.4s, #90\n\tmrs %3, fpcr\n\tmrs %4, fpsr\n\tmsr fpcr, %2\n\t"
                   "mov %0, %1\n\t" ALL_VECTORS("st")
                   : "+r"(p), "+r"(q), "=&r"(fpcr), "=&r"(seen), "=&r"(fpsr) : "r"(rounding)
                   : "memory", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13",
                     "v14", "v15", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27",
                     "v28", "v29", "v30", "v31");

  check("fcmla", out[0][0], 0x416000003f800000); /* 1 + 3 * 2^-25 rounded towards zero, 14 */
  check("fcmla, upper half", out[0][1], 0x40e0000041200000); /* 10, 7 */
  check("fcmla, fpsr", fpsr, 0x10);
  check("fcmla, fpcr", seen, rounding);
  for (unsigned i = 1; i < 32; i++) {
    check("fcmla, other registers", out[i][0], in[i][0]);
    check("fcmla, other registers", out[i][1], in[i][1]);
  }

  float64x2_t a = { 1, 2 }, b = { 10, 20 };
  __asm__ volatile("fcadd %0.2d, %0.2d, %1.2d, #90" : "+w"(a) : "w"(b));
  check("fcadd, real", vgetq_lane_f64(a, 0) == -19, 1);
  check("fcadd, imaginary", vgetq_lane_f64(a, 1) == 12, 1);
}

#define HALF __attribute__((noinline, target("fullfp16")))

/* Half precision: results in vector and general registers, the flags, and FPSR and FPCR of the program. */
HALF static void fp16(void)
{
  uint16x8_t a = { 0x3c00, 0x4000, 0x7c00, 0x0001, 0xbc00, 0x3555, 0x7bff, 0x8000 }; /* 1, 2, inf, 2^-24, -1, ... */
  uint16x8_t b = { 0x1000, 0x4200, 0xfc00, 0x3c00, 0x3c00, 0x4200, 0x7bff, 0x0000 }; /* 2^-11, 3, -inf, 1, ... */
  uint16x8_t r = vdupq_n_u16(0xffff);
  uint64_t fpcr, seen, fpsr, flags, x;

  /* towards plus infinity */
  __asm__ volatile("mrs %1, fpcr\n\tmsr fpcr, %6\n\tmsr fpsr, xzr\n\tfadd %0.8h, %4.8h, %5.8h\n\t"
                   "mrs %2, fpcr\n\tmrs %3, fpsr\n\tmsr fpcr, %1"
                   : "=&w"(r), "=&r"(fpcr), "=&r"(seen), "=&r"(fpsr) : "w"(a), "w"(b), "r"(1ull << 22));
  check("fadd .8h", vgetq_lane_u64(vreinterpretq_u64_u16(r), 0), 0x3c017e0045003c01);
  check("fadd .8h, upper half", vgetq_lane_u64(vreinterpretq_u64_u16(r), 1), 0x00007c0042ab0000);
  check("fadd .8h, fpsr", fpsr, 0x15); /* invalid, overflow, inexact */
  check("fadd .8h, fpcr", seen, 1 << 22);

  __asm__ volatile("fmla %0.4h, %1.4h, %2.h[1]" : "+w"(r) : "w"(vdupq_n_u16(0x3c00)), "w"(b)); /* 3 added */
  check("fmla .4h", vgetq_lane_u64(vreinterpretq_u64_u16(r), 0), 0x44007e0048004400);
  check("fmla .4h, upper half", vgetq_lane_u64(vreinterpretq_u64_u16(r), 1), 0);
  __asm__ volatile("fdiv %h0, %h1, %h2" : "=w"(r) : "w"(a), "w"(vdupq_n_u16(0x4200)));
  check("fdiv h", vgetq_lane_u64(vreinterpretq_u64_u16(r), 0), 0x3555);
  check("fdiv h, upper half", vgetq_lane_u64(vreinterpretq_u64_u16(r), 1), 0);

  __asm__ volatile("msr fpsr, xzr\n\tfcmp %h3, %h4\n\tmrs %0, nzcv\n\tfcvtzs %w1, %h5\n\tmrs %2, fpsr"
                   : "=&r"(flags), "=&r"(x), "=r"(fpsr) : "w"(a), "w"(b), "w"(vdupq_n_u16(0xfc00)) : "cc");
  check("fcmp h", flags >> 28, 2);
  check("fcvtzs h", x, 0x80000000);
  check("fcvtzs h, fpsr", fpsr, 1);
  __asm__ volatile("scvtf %h0, %1" : "=w"(r) : "r"(-3ll));
  check("scvtf h", vgetq_lane_u64(vreinterpretq_u64_u16(r), 0), 0xc200);
}

#define FHM __attribute__((noinline, target("fp16fml")))

FHM static void fhm(void)
{
  float32x4_t d = { 1, 2, 3, 4 };
  uint16x8_t n = { 0, 0, 0, 0, 0x3c00, 0x4000, 0x4200, 0x4400 }; /* 1, 2, 3, 4 in the upper half */

  __asm__ volatile("fmlal2 %0.4s, %1.4h, %1.4h" : "+w"(d) : "w"(n));
  check("fmlal2", vgetq_lane_u64(vreinterpretq_u64_f32(d), 0), 0x40c0000040000000);             /* 2, 6 */
  check("fmlal2, upper half", vgetq_lane_u64(vreinterpretq_u64_f32(d), 1), 0x41a0000041400000); /* 12, 20 */
  __asm__ volatile("fmlsl %0.2s, %1.2h, %1.h[5]" : "+w"(d) : "w"(n));
  check("fmlsl", vgetq_lane_u64(vreinterpretq_u64_f32(d), 0), 0x40c0000040000000);
  check("fmlsl, upper half", vgetq_lane_u64(vreinterpretq_u64_f32(d), 1), 0);
}

#define FCMA_HALF __attribute__((noinline, target("complxnum,fullfp16")))

FCMA_HALF static void fcma_half(void)
{
  uint16x8_t d = { 0x3c00, 0x4000 }, n = { 0x4000, 0x4200 }, m = { 0x4400, 0x4500 }; /* 1+2i, 2+3i, 4+5i */

  /* Together, #0 and #90 add the product, -7+22i. */
  __asm__ volatile("fcmla %0.4h, %1.4h, %2.4h, #0\n\tfcmla %0.4h, %1.4h, %2.h[0], #90" : "+w"(d) : "w"(n), "w"(m));
  check("fcmla .4h", vgetq_lane_u64(vreinterpretq_u64_u16(d), 0), 0x4e00c600); /* -6+24i */
  __asm__ volatile("fcadd %0.8h, %1.8h, %2.8h, #270" : "=w"(d) : "w"(n), "w"(m));
  check("fcadd .8h", vgetq_lane_u64(vreinterpretq_u64_u16(d), 0), 0xbc004700); /* 2+3i - i(4+5i) = 7-i */
}

int main(void)
{
  lse();
  rcpc();
  vectors();
  jscvt();
  rdm();
  fcma();
  fp16();
  fhm();
  fcma_half();
  return failed;
}
