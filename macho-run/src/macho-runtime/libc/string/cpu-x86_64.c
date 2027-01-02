/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* mrun_avx2_state: 0 unknown, 1 baseline, 2 AVX2, 3 AVX2 and AVX-512F/BW/VL. Tests may force a lower level.
   Threads and signal handlers racing on first use all store the same value. */
#include <cpuid.h>

unsigned mrun_avx2_state;

static __attribute__((cold, noinline)) unsigned probe_level(void) {
  unsigned a, b, c, d, lo, hi;

  __cpuid_count(0, 0, a, b, c, d);
  if (a < 7)
    return 1;

  __cpuid_count(1, 0, a, b, c, d);
  const unsigned need = (1u << 26) | (1u << 27) | (1u << 28); /* XSAVE, OSXSAVE, AVX */

  if ((c & need) != need)
    return 1;
  __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0)); /* faults without OSXSAVE */
  if ((lo & 6u) != 6u) /* XMM and YMM state */
    return 1;

  __cpuid_count(7, 0, a, b, c, d);
  if (!(b & (1u << 5)))
    return 1;
  const unsigned avx512 = (1u << 16) | (1u << 30) | (1u << 31); /* F, BW, VL */
  if ((b & avx512) == avx512 && (lo & 0xe0u) == 0xe0u) /* opmask, ZMM_Hi256, Hi16_ZMM */
    return 3;
  return 2;
}

int mrun_has_avx2(void) {
  unsigned v = __atomic_load_n(&mrun_avx2_state, __ATOMIC_RELAXED);

  if (!v) {
    v = probe_level();
    __atomic_store_n(&mrun_avx2_state, v, __ATOMIC_RELAXED);
  }
  return v >= 2;
}
