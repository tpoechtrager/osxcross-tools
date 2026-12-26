/* LDSMAX, LDSMIN, LDUMAX and LDUMIN of all sizes and orderings, their ST forms, and code that the program
   writes. The results are those of a CPU with LSE. */
#ifdef __APPLE__
#include <ptrauth.h>
#endif
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define LSE __attribute__((noinline, target("lse")))

static int errors;

/* RT is the register of the old value and the comma after it, or empty. */
#define OP(name, insn, rt, w) \
  LSE static uint64_t name(void* p, uint64_t v) { \
    uint64_t old = 0x1234567812345678; \
    __asm__ volatile(insn " %" w "1, " rt "[%2]" : "+r"(old) : "r"(v), "r"(p) : "memory"); \
    return old; \
  }
#define LD(op, order, sz, w) OP(ld##op##order##sz, "ld" #op #order #sz, "%" w "0, ", w)
#define ST(op, order, sz, w) OP(st##op##order##sz, "st" #op #order #sz, "", w)
#define ORDERS(op, sz, w) LD(op, , sz, w) LD(op, a, sz, w) LD(op, l, sz, w) LD(op, al, sz, w) ST(op, , sz, w) ST(op, l, sz, w)
#define OPS(sz, w) ORDERS(smax, sz, w) ORDERS(smin, sz, w) ORDERS(umax, sz, w) ORDERS(umin, sz, w)
OPS(b, "w")
OPS(h, "w")
OPS(, "w")
/* The 64-bit forms: x registers and no size suffix. */
#define OPS64(op) \
  OP(x_##op, "ld" #op, "%x0, ", "x") OP(x_##op##a, "ld" #op "a", "%x0, ", "x") OP(x_##op##l, "ld" #op "l", "%x0, ", "x") \
  OP(x_##op##al, "ld" #op "al", "%x0, ", "x") OP(x_st##op, "st" #op, "", "x") OP(x_st##op##l, "st" #op "l", "", "x")
OPS64(smax)
OPS64(smin)
OPS64(umax)
OPS64(umin)

typedef uint64_t (*Fn)(void*, uint64_t);
#define ROW(op, sz) {ld##op##sz, ld##op##a##sz, ld##op##l##sz, ld##op##al##sz, st##op##sz, st##op##l##sz}
#define ROW64(op) {x_##op, x_##op##a, x_##op##l, x_##op##al, x_st##op, x_st##op##l}
static const Fn fns[4][4][6] = {
  {ROW(smax, b), ROW(smin, b), ROW(umax, b), ROW(umin, b)},
  {ROW(smax, h), ROW(smin, h), ROW(umax, h), ROW(umin, h)},
  {ROW(smax, ), ROW(smin, ), ROW(umax, ), ROW(umin, )},
  {ROW64(smax), ROW64(smin), ROW64(umax), ROW64(umin)},
};
static const char* const opNames[] = {"smax", "smin", "umax", "umin"};
static const char* const forms[] = {"ld", "lda", "ldl", "ldal", "st", "stl"};

static uint64_t expected(int op, int bits, uint64_t old, uint64_t v) {
  const uint64_t mask = bits == 64 ? ~0ull : (1ull << bits) - 1, sign = 1ull << (bits - 1);
  /* Flipping the sign bit gives the order of the signed values. */
  const uint64_t flip = op < 2 ? sign : 0, a = (old & mask) ^ flip, b = (v & mask) ^ flip;
  const int max = !(op & 1);

  return ((max ? (b > a) : (b < a)) ? b : a) ^ flip;
}

static void table(void) {
  static const uint64_t values[] = {0, 1, 5, 0x7f, 0x80, 0x81, 0xfb, 0xff, 0x100, 0x7fff, 0x8000, 0xfffb, 0xffff,
                                    0x7fffffff, 0x80000000, 0x80000001, 0xfffffffb, 0xffffffff,
                                    0x7fffffffffffffff, 0x8000000000000000, 0xfffffffffffffffb, ~0ull};
  const int n = sizeof values / sizeof *values;
  static uint64_t mem[4];
  int shown = 0;

  for (int s = 0; s < 4; s++)
    for (int op = 0; op < 4; op++)
      for (int f = 0; f < 6; f++)
        for (int i = 0; i < n; i++)
          for (int j = 0; j < n; j++) {
            const int bytes = 1 << s, bits = 8 * bytes;
            const uint64_t mask = bits == 64 ? ~0ull : (1ull << bits) - 1;
            const uint64_t old = values[i] & mask, v = values[j];
            uint8_t want[32];

            memset(mem, 0xa5, sizeof mem);
            memcpy((char*)mem + 8, &old, bytes);
            memcpy(want, mem, sizeof want);
            const uint64_t result = expected(op, bits, old, v);
            memcpy(want + 8, &result, bytes);
            const uint64_t got = fns[s][op][f]((char*)mem + 8, v);
            /* The ST forms leave the register of the caller alone. */
            const uint64_t wantGot = f < 4 ? old : 0x1234567812345678;

            if ((got != wantGot || memcmp(mem, want, sizeof want)) && ++errors && shown++ < 10) {
              uint64_t now = 0;
              memcpy(&now, (char*)mem + 8, bytes);
              printf("%s%s %d bit: memory 0x%llx, operand 0x%llx: memory 0x%llx (want 0x%llx), old 0x%llx\n", forms[f],
                     opNames[op], bits, (unsigned long long)old, (unsigned long long)v, (unsigned long long)now,
                     (unsigned long long)result, (unsigned long long)got);
            }
          }
}

/* The register of the operand is also that of the result, the address is in sp, the operand is the zero
   register, and two instructions follow each other. */
LSE static void registers(void) {
  uint32_t m = 0xffffffff, r = 7, t;

  __asm__ volatile("ldsmax %w0, %w0, [%1]" : "+r"(r) : "r"(&m) : "memory");
  if (r != 0xffffffff || m != 7)
    printf("Rs == Rt: %x %x\n", r, m), errors++;
  m = 0x80000000;
  __asm__ volatile("sub sp, sp, #16\n\tstr %w1, [sp]\n\tldsmin wzr, %w0, [sp]\n\tldr %w1, [sp]\n\tadd sp, sp, #16"
                   : "=&r"(t), "+r"(m) :: "memory");
  if (t != 0x80000000 || m != 0x80000000)
    printf("sp, wzr: %x %x\n", t, m), errors++;
  uint16_t h = 0xfff0;
  uint32_t a, b;

  __asm__ volatile("ldsmaxh %w3, %w0, [%2]\n\tldsminh %w4, %w1, [%2]"
                   : "=&r"(a), "=&r"(b) : "r"(&h), "r"(3), "r"(-9) : "memory");
  if (a != 0xfff0 || b != 3 || h != 0xfff7)
    printf("two in a row: %x %x %x\n", a, b, h), errors++;
}

/* ldsmaxh w1, w0, [x0]; ret. The function takes the address and the operand. */
static const uint32_t generated[] = {0x78214000, 0xd65f03c0};
typedef uint32_t (*Generated)(void*, uint32_t);

static Generated function(void* p) {
#ifdef __APPLE__
  p = ptrauth_sign_unauthenticated(p, ptrauth_key_asia, 0);
#endif
  return (Generated)p;
}

static void checkGenerated(Generated f, const char* what) {
  uint16_t h = 0x8000;
  const uint32_t old = f(&h, 2);

  if (old != 0x8000 || h != 2)
    printf("%s: memory 0x%x, old 0x%x\n", what, h, old), errors++;
}

/* Code that was written and then made executable, code in a mapping that is writable and executable, and code
   in a file. */
static void written(void) {
  const size_t pg = (size_t)getpagesize();

  for (int rwx = 0; rwx < 2; rwx++) {
    uint32_t* p = mmap(0, pg, PROT_READ | PROT_WRITE | (rwx ? PROT_EXEC : 0), MAP_PRIVATE | MAP_ANON, -1, 0);

    if (p == MAP_FAILED) {
#ifdef __APPLE__
      if (!rwx)
#endif
        errors++;
      continue;
    }
    memcpy(p + 8 * rwx, generated, sizeof generated);
    if (!rwx && mprotect(p, pg, PROT_READ | PROT_EXEC)) {
      errors++;
      continue;
    }
    __builtin___clear_cache((char*)p, (char*)p + pg);
    checkGenerated(function(p + 8 * rwx), rwx ? "writable code" : "protected code");
    munmap(p, pg);
  }

  /* A file that is mapped executable. */
  FILE* f = tmpfile();

  if (!f || fwrite(generated, sizeof generated, 1, f) != 1 || fflush(f)) {
    errors++;
    return;
  }

  void* p = mmap(0, pg, PROT_READ | PROT_EXEC, MAP_PRIVATE, fileno(f), 0);

#ifndef __APPLE__
  if (p == MAP_FAILED) {
    errors++;
    return;
  }
#endif
  if (p != MAP_FAILED) /* macOS may refuse code without a signature */
    checkGenerated(function(p), "file");
  fclose(f);
}

/* Threads that take turns in the middle of the loop. */
static int32_t shared;

LSE static void* thread(void* arg) {
  const int32_t base = (int32_t)(intptr_t)arg;

  for (int32_t i = 0; i < 20000; i++) {
    int32_t v = base + i - 30000, old;

    __asm__ volatile("ldsmax %w1, %w0, [%2]" : "=&r"(old) : "r"(v), "r"(&shared) : "memory");
    if (__atomic_load_n(&shared, __ATOMIC_SEQ_CST) < (v > old ? v : old))
      return (void*)1;
  }
  return 0;
}

static void threads(void) {
  pthread_t t[4];
  void* r;

  shared = INT32_MIN;
  for (int i = 0; i < 4; i++)
    pthread_create(&t[i], 0, thread, (void*)(intptr_t)(i * 1000));
  for (int i = 0; i < 4; i++) {
    pthread_join(t[i], &r);
    if (r)
      printf("threads: a value got smaller\n"), errors++;
  }
  if (shared != 3000 + 19999 - 30000)
    printf("threads: %d\n", shared), errors++;
}

int main(void) {
  table();
  registers();
  written();
  threads();
  printf("%d errors\n", errors);
  return errors != 0;
}
