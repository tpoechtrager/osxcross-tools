/* Whether the string and memory functions may use AVX2: the CPU has it (CPUID) and the system saves the YMM registers
   (XGETBV). The answer is kept in mrun_avx2_state: 0 not asked yet, 1 no, 2 yes. A test may set it. It needs no
   initializer and no lock: threads and signal handlers that ask at the same time store the same value. */
#include <cpuid.h>

unsigned mrun_avx2_state;

static __attribute__((cold, noinline)) int probe_avx2(void) {
  unsigned a, b, c, d, lo, hi;

  __cpuid_count(0, 0, a, b, c, d);
  if (a < 7)
    return 0;

  __cpuid_count(1, 0, a, b, c, d);
  const unsigned need = (1u << 26) | (1u << 27) | (1u << 28); /* XSAVE, OSXSAVE, AVX */

  if ((c & need) != need)
    return 0;
  __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0)); /* faults without OSXSAVE */
  if ((lo & 6u) != 6u) /* XMM and YMM state */
    return 0;

  __cpuid_count(7, 0, a, b, c, d);
  return (b >> 5) & 1u;
}

int mrun_has_avx2(void) {
  unsigned v = __atomic_load_n(&mrun_avx2_state, __ATOMIC_RELAXED);

  if (!v) {
    v = 1u + (unsigned)probe_avx2();
    __atomic_store_n(&mrun_avx2_state, v, __ATOMIC_RELAXED);
  }
  return v == 2;
}
