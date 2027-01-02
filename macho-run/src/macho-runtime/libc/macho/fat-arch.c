/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* NXFindBestFatArch of <mach-o/arch.h>: the slice of a universal file that runs best on a CPU type and subtype. The
   fat_arch structs are in the byte order of the host. NXFreeArchInfo frees nothing: the NXArchInfo of bsd-compat.c are
   static. NXCombineCpuSubtypes gives the subtype that code of both subtypes needs, or -1. */
#include <mach-o/arch.h>
#include <mach-o/fat.h>
#include <mach/machine.h>
#include <stddef.h>
#include <stdint.h>

#define SUB(s) ((s) & 0x00ffffff) /* without the capability bits */

/* The subtypes that SUBTYPE of CPUTYPE runs, best first; -1 ends the list. */
static const int* compatible(int cputype, int subtype) {
  static const int arm_v7s[] = {11, 9, 6, 7, 5, 0, -1}, arm_v7f[] = {10, 9, 6, 7, 5, 0, -1},
                   arm_v7[] = {9, 6, 7, 5, 0, -1}, arm_v7k[] = {12, -1}, arm_v6[] = {6, 7, 5, 0, -1},
                   arm_v5[] = {7, 5, 0, -1}, arm_v4t[] = {5, 0, -1}, arm_v7em[] = {16, 15, 14, 0, -1},
                   arm_v7m[] = {15, 14, 0, -1}, arm_v6m[] = {14, 0, -1};
  static const int a64_e[] = {2, 1, 0, -1}, a64_v8[] = {1, 0, -1}, a64_all[] = {0, 1, -1}, a64_32[] = {1, 0, -1};
  static const int x86_h[] = {8, 3, -1}, x86[] = {3, -1}, ppc[] = {0, -1};

  switch (cputype) {
    case 12: /* ARM */
      switch (subtype) {
        case 5: return arm_v4t;
        case 6: return arm_v6;
        case 7: return arm_v5;
        case 9: return arm_v7;
        case 10: return arm_v7f;
        case 11: return arm_v7s;
        case 12: return arm_v7k;
        case 14: return arm_v6m;
        case 15: return arm_v7m;
        case 16: return arm_v7em;
      }
      break;
    case 0x0100000c: /* ARM64 */
      return subtype == 2 ? a64_e : subtype == 1 ? a64_v8 : a64_all;
    case 0x0200000c: /* ARM64_32 */
      return a64_32;
    case 0x01000007: /* X86_64 */
      return subtype == 8 ? x86_h : x86;
    case 7: /* i386 */
      return x86;
    case 18:         /* PowerPC */
    case 0x01000012: /* PowerPC 64 */
      return ppc;
  }

  return NULL;
}

#define FIND_BEST(name, type)                                                                                          \
  struct type* name(cpu_type_t cputype, cpu_subtype_t cpusubtype, struct type* arches, uint32_t count) {               \
    const int* list = compatible(cputype, SUB(cpusubtype));                                                            \
                                                                                                                       \
    for (uint32_t i = 0; i < count; i++)                                                                               \
      if (arches[i].cputype == cputype && SUB(arches[i].cpusubtype) == SUB(cpusubtype))                                \
        return &arches[i];                                                                                             \
                                                                                                                       \
    for (; list && *list >= 0; list++)                                                                                 \
      for (uint32_t i = 0; i < count; i++)                                                                             \
        if (arches[i].cputype == cputype && SUB(arches[i].cpusubtype) == *list)                                        \
          return &arches[i];                                                                                           \
                                                                                                                       \
    return NULL;                                                                                                       \
  }

FIND_BEST(NXFindBestFatArch, fat_arch)
#ifdef FAT_MAGIC_64 /* not in the iPhoneOS 4.2 SDK */
FIND_BEST(NXFindBestFatArch_64, fat_arch_64)
#endif

cpu_subtype_t NXCombineCpuSubtypes(cpu_type_t cputype, cpu_subtype_t first, cpu_subtype_t second) {
  int a = SUB(first), b = SUB(second);
  int all = cputype == 7 || cputype == 0x01000007 ? 3 : 0;

  if (a == b)
    return first;

  if (!compatible(cputype, a) || (cputype == 0x0100000c && (a == 2 || b == 2))) /* arm64e has an ABI of its own */
    return -1;

  if (a == all)
    return second;

  if (b == all)
    return first;

  for (const int* list = compatible(cputype, a); *list >= 0; list++)
    if (*list == b)
      return first;

  for (const int* list = compatible(cputype, b); list && *list >= 0; list++)
    if (*list == a)
      return second;

  return -1;
}

void NXFreeArchInfo(const NXArchInfo* info) {
  (void)info;
}
