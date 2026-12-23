/* Vector immediates of MOVI. Unicorn 2.1.4 on a 32-bit x86 host gets them wrong without
   src/loader/patches/unicorn-2.1.4-x86-host-movi.patch. */
#include <stdint.h>

#define CHECK(n, insn, want) \
  do { \
    uint64_t lo, hi; \
    __asm__ volatile(insn "\n fmov %0, d0\n mov %1, v0.d[1]" : "=r"(lo), "=r"(hi) : : "v0"); \
    if (lo != want##ull || hi != want##ull) return n; \
  } while (0)

#define CHECK_D(n, insn, want) \
  do { \
    uint64_t lo; \
    __asm__ volatile(insn "\n fmov %0, d0" : "=r"(lo) : : "v0"); \
    if (lo != want##ull) return n; \
  } while (0)

int main(void)
{
  CHECK(1, "movi v0.2d, #0xffffffff00000000", 0xffffffff00000000);
  CHECK(2, "movi v0.2d, #0x00000000000000ff", 0x00000000000000ff);
  CHECK(3, "movi v0.4s, #0x12", 0x0000001200000012);
  CHECK(4, "movi v0.8h, #0x12", 0x0012001200120012);
  CHECK(5, "movi v0.16b, #0x12", 0x1212121212121212);
  CHECK(6, "movi v0.2d, #0x0000ffff0000ffff", 0x0000ffff0000ffff);
  CHECK(7, "mvni v0.4s, #0x12", 0xffffffedffffffed);
  CHECK_D(8, "movi d0, #0xffffffff00000000", 0xffffffff00000000);
  CHECK_D(9, "movi v0.2s, #0x12", 0x0000001200000012);
  return 0;
}
