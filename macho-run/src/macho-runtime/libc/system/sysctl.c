/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* sysctl, sysctlbyname, sysctlnametomib, uname and gethostname. The values come from the host through mrun_sysinfo
   (src/loader/syscalls/system/system-info.cpp) where the host has them, from the architecture and the SDK
   that the runtime was built for otherwise, and for x86_64 from the cpuid instruction. */
#include <Availability.h>
#include <TargetConditionals.h>
#include <errno.h>
#include <mach/machine.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/sysctl.h>
#include <sys/syslimits.h>
#include <sys/utsname.h>

#include "mrun-sysinfo.h"

extern long mrun_sysinfo(long what, void* buf, unsigned long size, long arg);
extern int getpid(void);
extern int getpagesize(void);
extern int mrun_host_snapshot(struct mrun_sysinfo_host* h);
extern int mrun_cpu_count(void);

/* ---- the system that the runtime stands for ---- */

/* Version of the SDK, as in <Availability.h>: major * 10000 + minor * 100 + patch. */
#if TARGET_OS_MACCATALYST /* the iOS version of the SDK: 14 is macOS 11, 18 is macOS 15; 13.1 is 10.15 */
#define PLATFORM 0
#if __IPHONE_OS_VERSION_MAX_ALLOWED >= 260000
#define SDK_VERSION __IPHONE_OS_VERSION_MAX_ALLOWED
#elif __IPHONE_OS_VERSION_MAX_ALLOWED >= 140000
#define SDK_VERSION (__IPHONE_OS_VERSION_MAX_ALLOWED - 30000)
#else
#define SDK_VERSION 101500
#endif
#elif TARGET_OS_OSX
/* macOS programs see macOS 26.0 whatever the SDK, or the version of the loader's MACHO_RUN_OS_VERSION (os_version). */
#define PLATFORM 0
#define MACOS_PROGRAM 1
#define SDK_VERSION MRUN_MACOS_VERSION
#define MAC_BUILD MRUN_MACOS_BUILD
#define MAC_KERNEL "Fri May 30 19:24:43 PDT 2025; root:xnu-12377.0.81.0.3~308"
#elif TARGET_OS_WATCH
#define PLATFORM 2
#define SDK_VERSION __WATCH_OS_VERSION_MAX_ALLOWED
#elif TARGET_OS_VISION
#define PLATFORM 3
#define SDK_VERSION __VISION_OS_VERSION_MAX_ALLOWED
#else /* iOS and tvOS, which have the same numbers */
#define PLATFORM 1
#define SDK_VERSION __IPHONE_OS_VERSION_MAX_ALLOWED
#endif

/* The version of the OS, encoded like SDK_VERSION. */
static int os_version(void) {
#ifdef MACOS_PROGRAM
  extern long mrun_sysinfo(long what, void* buf, unsigned long size, long arg);
  static int cached;

  if (!cached) {
    uint64_t v = 0;

    if (mrun_sysinfo(MRUN_SYSINFO_OS_VERSION, &v, sizeof v, 0) != (long)sizeof v || !v)
      v = SDK_VERSION;
    cached = (int)v;
  }

  return cached;
#else
  return SDK_VERSION;
#endif
}

/* The major version of Darwin that belongs to an OS release. From version 26 on, every platform has the number
   of the OS minus one. */
static int darwin_major(void) {
#ifdef MACOS_PROGRAM
  return (int)mrun_darwin_major_of_macos((unsigned)os_version());
#else
  int major = os_version() / 10000;

  if (major >= 26)
    return major - 1;

  switch (PLATFORM) {
    case 0: { /* Mac Catalyst, with the versions of macOS: 10.x is Darwin x + 4, 11 is 20 and so on */
      int minor = os_version() / 100 % 100;

      return major == 10 ? minor + 4 : major + 9;
    }
    case 2: /* watchOS 2 is Darwin 15 */
      return major + 13;
    case 3: /* visionOS 1 is Darwin 23 */
      return major + 22;
    default: /* iOS 5 is Darwin 11; iOS 3 and 4 are 10 */
      return major < 5 ? 10 : major + 6;
  }
#endif
}

static char* put_uint(char* p, unsigned v) {
  char t[12];
  int n = 0;

  do
    t[n++] = (char)('0' + v % 10);
  while ((v /= 10) != 0);

  while (n)
    *p++ = t[--n];
  return p;
}

/* "24.0.0"; on macOS the minor version follows that of the OS (15.5 is 24.5.0, 10.15.6 is 19.6.0). */
static void release_string(char* s) {
  char* p = put_uint(s, (unsigned)darwin_major());
  int minor = 0;

#ifdef MACOS_PROGRAM
  minor = os_version() / 10000 == 10 ? os_version() % 100 : os_version() / 100 % 100;
#endif
  *p++ = '.';
  p = put_uint(p, (unsigned)minor);
  strcpy(p, ".0");
}

/* "15.4": the version of the OS, with the patch level when it has one. */
static void product_version(char* s) {
  char* p = put_uint(s, os_version() / 10000);

  *p++ = '.';
  p = put_uint(p, os_version() / 100 % 100);

  if (os_version() % 100) {
    *p++ = '.';
    p = put_uint(p, os_version() % 100);
  }

  *p = 0;
}

#if defined(__x86_64__)
#define ARCH_NAME "x86_64"
#define KERNEL_FLAVOR "X86_64"
#elif defined(__ARM64_ARCH_8_32__)
#define ARCH_NAME "arm64_32"
#define KERNEL_FLAVOR "ARM64_32"
#elif defined(__aarch64__)
#define ARCH_NAME "arm64"
#define KERNEL_FLAVOR "ARM64"
#else
#define ARCH_NAME "arm"
#define KERNEL_FLAVOR "ARM"
#endif

/* "Darwin Kernel Version 24.0.0: macho-run; root:xnu/RELEASE_ARM64"; on macOS 26.0 the string of that release */
static void version_string(char* s) {
  strcpy(s, "Darwin Kernel Version ");
  release_string(s + strlen(s));
#ifdef MACOS_PROGRAM
  if (os_version() == SDK_VERSION) {
    strcat(s, ": " MAC_KERNEL "/RELEASE_" KERNEL_FLAVOR);
    return;
  }
#endif
  strcat(s, ": macho-run; root:xnu/RELEASE_" KERNEL_FLAVOR);
}

/* The build of the OS: that of macOS 26.0, else the Darwin version and a fixed letter and number, like "24A0". */
static void build_string(char* s) {
#ifdef MACOS_PROGRAM
  if (os_version() == SDK_VERSION) {
    strcpy(s, MAC_BUILD);
    return;
  }
#endif
  char* p = put_uint(s, (unsigned)darwin_major());

  strcpy(p, "A0");
}

/* The platform numbers of <mach-o/loader.h> that __builtin_available passes for this program, and the version that
   they compare with: that of a Mac Catalyst program is its iOS version. */
#if TARGET_OS_MACCATALYST
#define OWN_PLATFORM(p) ((p) == 6)
#define AVAILABILITY_VERSION __IPHONE_OS_VERSION_MAX_ALLOWED
#else
#if TARGET_OS_OSX
#define OWN_PLATFORM(p) ((p) == 1)
#elif TARGET_OS_WATCH
#define OWN_PLATFORM(p) ((p) == 4 || (p) == 9)
#elif TARGET_OS_VISION
#define OWN_PLATFORM(p) ((p) == 11 || (p) == 12)
#elif TARGET_OS_TV
#define OWN_PLATFORM(p) ((p) == 3 || (p) == 8)
#else
#define OWN_PLATFORM(p) ((p) == 2 || (p) == 7)
#endif
#define AVAILABILITY_VERSION os_version()
#endif

struct mrun_build_version {
  uint32_t platform, version; /* version: 0xMMMMmmpp */
};

/* The dyld function behind __builtin_available (compiler-rt's os_version_check). As on macOS 26, the first entry for
   the platform of the program decides, and without one the answer is yes. */
_Bool _availability_version_check(uint32_t count, const struct mrun_build_version* versions) {
  unsigned v = (unsigned)AVAILABILITY_VERSION;
  uint32_t current = (v / 10000) << 16 | (v / 100 % 100) << 8 | v % 100;

  for (uint32_t i = 0; i < count; i++)
    if (OWN_PLATFORM(versions[i].platform))
      return versions[i].version <= current;

  return 1;
}

/* hw.model: the identifier of a machine of the platform. These are placeholders; the emulator is none of them. */
#if TARGET_OS_OSX || TARGET_OS_MACCATALYST || TARGET_OS_SIMULATOR
#if defined(__x86_64__)
#define MODEL "MacBookPro16,1"
#else
#define MODEL "Mac14,2"
#endif
#elif TARGET_OS_WATCH
#define MODEL "N131sAP"
#elif TARGET_OS_TV
#define MODEL "J305AP"
#elif TARGET_OS_VISION
#define MODEL "N301AP"
#elif defined(__arm__)
#define MODEL "N94AP"
#else
#define MODEL "D63AP"
#endif

int mrun_cpu_type(void) {
#if defined(__x86_64__)
  return CPU_TYPE_X86_64;
#elif defined(__ARM64_ARCH_8_32__)
  return CPU_TYPE_ARM64_32;
#elif defined(__aarch64__)
  return CPU_TYPE_ARM64;
#else
  return CPU_TYPE_ARM;
#endif
}

int mrun_cpu_subtype(void) {
#if defined(__x86_64__)
  return CPU_SUBTYPE_X86_64_ALL;
#elif defined(__arm64e__)
  return CPU_SUBTYPE_ARM64E;
#elif defined(__ARM64_ARCH_8_32__)
  return CPU_SUBTYPE_ARM64_32_V8;
#elif defined(__aarch64__)
  return CPU_SUBTYPE_ARM64_ALL;
#elif defined(__ARM_ARCH_7K__)
  return CPU_SUBTYPE_ARM_V7K;
#elif defined(__ARM_ARCH_7S__)
  return CPU_SUBTYPE_ARM_V7S;
#elif defined(__ARM_ARCH_6K__) || defined(__ARM_ARCH_6__)
  return CPU_SUBTYPE_ARM_V6;
#else
  return CPU_SUBTYPE_ARM_V7;
#endif
}

/* The tick of the timebase that hw.tbfrequency and mach_timebase_info describe: 24 MHz on arm64, nanoseconds
   elsewhere. */
#if defined(__aarch64__)
#define TB_FREQUENCY 24000000LL
#else
#define TB_FREQUENCY 1000000000LL
#endif

/* ---- cpuid (x86_64) ---- */
#if defined(__x86_64__)
static void cpuid(unsigned leaf, unsigned sub, unsigned r[4]) {
  __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(sub));
}

/* A bit of a cpuid register: leaf, sub-leaf, register (0 eax, 1 ebx, 2 ecx, 3 edx) and bit. */
static int cpuid_bit(unsigned leaf, unsigned sub, int reg, int bit) {
  unsigned r[4];

  cpuid(0, 0, r);
  if (leaf > r[0])
    return 0;
  cpuid(leaf, sub, r);
  return (r[reg] >> bit) & 1;
}

struct x86_opt {
  const char* name; /* after "hw.optional." */
  unsigned char leaf, sub, reg, bit;
};

static const struct x86_opt x86_opts[] = {
    {"mmx", 1, 0, 3, 23},        {"sse", 1, 0, 3, 25},        {"sse2", 1, 0, 3, 26},
    {"sse3", 1, 0, 2, 0},        {"supplementalsse3", 1, 0, 2, 9},
    {"sse4_1", 1, 0, 2, 19},     {"sse4_2", 1, 0, 2, 20},     {"aes", 1, 0, 2, 25},
    {"avx1_0", 1, 0, 2, 28},     {"fma", 1, 0, 2, 12},        {"f16c", 1, 0, 2, 29},
    {"rdrand", 1, 0, 2, 30},     {"avx2_0", 7, 0, 1, 5},      {"enfstrg", 7, 0, 1, 9},
    {"avx512f", 7, 0, 1, 16},    {"avx512dq", 7, 0, 1, 17},   {"avx512ifma", 7, 0, 1, 21},
    {"avx512cd", 7, 0, 1, 28},   {"avx512bw", 7, 0, 1, 30},   {"avx512vl", 7, 0, 1, 31},
    {"avx512vbmi", 7, 0, 2, 1},  {"x86_64", 0, 0, 0, 0},      {"floatingpoint", 0, 0, 0, 0},
};
#define NOPTS (sizeof x86_opts / sizeof x86_opts[0])

static int opt_value(const struct mrun_sysinfo_host* h, int i) {
  (void)h;
  return x86_opts[i].leaf == 0 ? 1 : cpuid_bit(x86_opts[i].leaf, x86_opts[i].sub, x86_opts[i].reg, x86_opts[i].bit);
}

static const char* opt_name(int i) {
  return x86_opts[i].name;
}

/* The names of the bits of cpuid leaf 1 (edx, ecx) and leaf 7 (ebx, ecx) as machdep.cpu.features and
   machdep.cpu.leaf7_features print them; 0 for a bit without a name. */
static const char* const feat_edx[32] = {
    "FPU", "VME", "DE", "PSE", "TSC", "MSR", "PAE", "MCE", "CX8", "APIC", 0, "SEP", "MTRR", "PGE", "MCA", "CMOV",
    "PAT", "PSE36", "PSN", "CLFSH", 0, "DS", "ACPI", "MMX", "FXSR", "SSE", "SSE2", "SS", "HTT", "TM", 0, "PBE"};
static const char* const feat_ecx[32] = {
    "SSE3", "PCLMULQDQ", "DTES64", "MON", "DSCPL", "VMX", "SMX", "EST", "TM2", "SSSE3", "CNXT-ID", "SDBG", "FMA",
    "CX16", "xTPR", "PDCM", 0, "PCID", "DCA", "SSE4.1", "SSE4.2", "x2APIC", "MOVBE", "POPCNT", "TSCTMR", "AES",
    "XSAVE", "OSXSAVE", "AVX1.0", "F16C", "RDRAND", 0};
static const char* const feat7_ebx[32] = {
    0, 0, 0, "BMI1", 0, "AVX2", 0, "SMEP", "BMI2", "ERMS", "INVPCID", 0, 0, "FPU_CSDS", 0, 0,
    "AVX512F", "AVX512DQ", "RDSEED", "ADX", "SMAP", "AVX512IFMA", 0, "CLFSOPT", "CLWB", 0, 0, 0, "AVX512CD", "SHA",
    "AVX512BW", "AVX512VL"};
static const char* const feat7_ecx[32] = {0, "AVX512VBMI", "UMIP", "PKU", "OSPKE"};

static void add_names(char* out, size_t cap, unsigned v, const char* const* names) {
  for (int i = 0; i < 32; i++) {
    if (((v >> i) & 1) && names[i]) {
      size_t n = strlen(out), k = strlen(names[i]);

      if (n + k + 2 > cap)
        return;
      if (n)
        out[n++] = ' ';
      memcpy(out + n, names[i], k + 1);
    }
  }
}

static void x86_brand(char* s) {
  unsigned r[4], i;

  cpuid(0x80000000u, 0, r);

  if (r[0] < 0x80000004u) {
    strcpy(s, "x86_64 processor");
    return;
  }

  for (i = 0; i < 3; i++) {
    cpuid(0x80000002u + i, 0, r);
    memcpy(s + 16 * i, r, 16);
  }

  s[48] = 0;

  for (i = (unsigned)strlen(s); i > 0 && s[i - 1] == ' '; i--)
    s[i - 1] = 0;
  while (*s == ' ')
    memmove(s, s + 1, strlen(s));
}
#else
struct arm_opt {
  const char* name;
  unsigned char word; /* 0 HWCAP, 1 HWCAP2, 2 always, 3 never */
  unsigned char bit;
};

#if defined(__aarch64__)
static const struct arm_opt arm_opts[] = {
    {"floatingpoint", 2, 0},
    {"neon", 0, 1},
    {"neon_hpfp", 0, 1},
    {"neon_fp16", 0, 10},
    {"armv8_1_atomics", 0, 8},
    {"armv8_2_fhm", 0, 23},
    {"armv8_2_sha512", 0, 21},
    {"armv8_2_sha3", 0, 17},
    {"armv8_3_compnum", 0, 14},
    {"armv8_crc32", 0, 7},
    {"AdvSIMD", 0, 1},
    {"AdvSIMD_HPFPCvt", 0, 1},
    {"arm.FEAT_AES", 0, 3},
    {"arm.FEAT_BF16", 1, 14},
    {"arm.FEAT_BTI", 1, 17},
    {"arm.FEAT_CRC32", 0, 7},
    {"arm.FEAT_DIT", 0, 24},
    {"arm.FEAT_DPB", 0, 16},
    {"arm.FEAT_DPB2", 1, 0},
    {"arm.FEAT_DotProd", 0, 20},
    {"arm.FEAT_ECV", 1, 19},
    {"arm.FEAT_FCMA", 0, 14},
    {"arm.FEAT_FHM", 0, 23},
    {"arm.FEAT_FP16", 0, 9},
    {"arm.FEAT_FRINTTS", 1, 8},
    {"arm.FEAT_FlagM", 0, 27},
    {"arm.FEAT_FlagM2", 1, 7},
    {"arm.FEAT_I8MM", 1, 13},
    {"arm.FEAT_JSCVT", 0, 13},
    {"arm.FEAT_LRCPC", 0, 15},
    {"arm.FEAT_LRCPC2", 0, 26},
    {"arm.FEAT_LSE", 0, 8},
    {"arm.FEAT_LSE2", 0, 25},
    {"arm.FEAT_PAuth", 0, 30},
    {"arm.FEAT_PMULL", 0, 4},
    {"arm.FEAT_RDM", 0, 12},
    {"arm.FEAT_SB", 0, 29},
    {"arm.FEAT_SHA1", 0, 5},
    {"arm.FEAT_SHA256", 0, 6},
    {"arm.FEAT_SHA3", 0, 17},
    {"arm.FEAT_SHA512", 0, 21},
    {"arm.FEAT_SME", 1, 23},
    {"arm.FEAT_SME2", 1, 37},
    {"arm.FEAT_SSBS", 0, 28},
};
#else /* 32-bit ARM: ARMv6 has no NEON */
static const struct arm_opt arm_opts[] = {
    {"floatingpoint", 2, 0},
#if defined(__ARM_ARCH_6__) || defined(__ARM_ARCH_6K__) || defined(__ARM_ARCH_6ZK__)
    {"neon", 3, 0},
#else
    {"neon", 2, 0},
#endif
};
#endif
#define NOPTS (sizeof arm_opts / sizeof arm_opts[0])

static int opt_value(const struct mrun_sysinfo_host* h, int i) {
  const struct arm_opt* o = &arm_opts[i];

  if (o->word == 2)
    return 1;
  if (o->word == 3)
    return 0;
  return (int)(((o->word ? h->hwcap2 : h->hwcap) >> o->bit) & 1);
}

static const char* opt_name(int i) {
  return arm_opts[i].name;
}
#endif

/* ---- the table of names ---- */

enum {
  V_NONE,
  V_NCPU, V_ACTIVECPU, V_PHYSICALCPU, V_LOGICALCPU, V_PACKAGES, V_MEMSIZE, V_PHYSMEM, V_USERMEM, V_PAGESIZE,
  V_PAGESIZE32, V_CACHELINE, V_L1I, V_L1D, V_L2, V_L3, V_CPUFREQ, V_BYTEORDER, V_MACHINE, V_MODEL, V_CPUTYPE,
  V_CPUSUBTYPE, V_CPU64, V_TBFREQ, V_NPERFLEVELS, V_FLOATINGPT,
  K_OSTYPE, K_OSRELEASE, K_OSREV, K_VERSION, K_OSVERSION, K_PRODUCTVERSION, K_HOSTNAME, K_BOOTTIME, K_MAXPROC,
  K_MAXFILES, K_ARGMAX, K_POSIX1, K_SAVED_IDS, K_JOB_CONTROL, K_NGROUPS, K_PROC_PID,
  K_MAXFILESPERPROC, K_MAXPROCPERUID, K_SOMAXCONN, K_ZERO,
  M_BRAND, M_CORES, M_THREADS, M_VENDOR, M_FAMILY, M_MODEL, M_STEPPING, M_FEATURES, M_LEAF7, M_CORES_PKG,
  I_LOADAVG, I_SWAPUSAGE,
  O_OPTIONAL,  /* hw.optional.*, ARG is the index in the table of the architecture */
  P_LEVEL      /* hw.perflevelN.*, ARG is N * 16 + the field */
};

struct ent {
  const char* name;
  unsigned char top;  /* CTL_KERN, CTL_HW, ... */
  unsigned short sub; /* the number below TOP; 0: a dynamic number, 0x2000 + the index in the table */
  unsigned short sub2;
  unsigned char id;
};

#define DYN 0
static const struct ent ents[] = {
    {"hw.ncpu", CTL_HW, HW_NCPU, 0, V_NCPU},
    {"hw.availcpu", CTL_HW, HW_AVAILCPU, 0, V_NCPU},
    {"hw.activecpu", CTL_HW, DYN, 0, V_ACTIVECPU},
    {"hw.physicalcpu", CTL_HW, DYN, 0, V_PHYSICALCPU},
    {"hw.physicalcpu_max", CTL_HW, DYN, 0, V_PHYSICALCPU},
    {"hw.logicalcpu", CTL_HW, DYN, 0, V_LOGICALCPU},
    {"hw.logicalcpu_max", CTL_HW, DYN, 0, V_LOGICALCPU},
    {"hw.packages", CTL_HW, DYN, 0, V_PACKAGES},
    {"hw.memsize", CTL_HW, HW_MEMSIZE, 0, V_MEMSIZE},
    {"hw.memsize_usable", CTL_HW, DYN, 0, V_MEMSIZE},
    {"hw.physmem", CTL_HW, HW_PHYSMEM, 0, V_PHYSMEM},
    {"hw.usermem", CTL_HW, HW_USERMEM, 0, V_USERMEM},
    {"hw.pagesize", CTL_HW, HW_PAGESIZE, 0, V_PAGESIZE},
    {"hw.pagesize32", CTL_HW, DYN, 0, V_PAGESIZE32},
    {"hw.cachelinesize", CTL_HW, HW_CACHELINE, 0, V_CACHELINE},
    {"hw.l1icachesize", CTL_HW, HW_L1ICACHESIZE, 0, V_L1I},
    {"hw.l1dcachesize", CTL_HW, HW_L1DCACHESIZE, 0, V_L1D},
    {"hw.l2cachesize", CTL_HW, HW_L2CACHESIZE, 0, V_L2},
    {"hw.l3cachesize", CTL_HW, HW_L3CACHESIZE, 0, V_L3},
    {"hw.cpufrequency", CTL_HW, HW_CPU_FREQ, 0, V_CPUFREQ},
    {"hw.cpufrequency_max", CTL_HW, DYN, 0, V_CPUFREQ},
    {"hw.byteorder", CTL_HW, HW_BYTEORDER, 0, V_BYTEORDER},
    {"hw.machine", CTL_HW, HW_MACHINE, 0, V_MACHINE},
    {"hw.model", CTL_HW, HW_MODEL, 0, V_MODEL},
#if TARGET_OS_OSX || TARGET_OS_MACCATALYST || TARGET_OS_SIMULATOR
    {"hw.product", CTL_HW, DYN, 0, V_MODEL}, /* that of a Mac is its model; iOS has another name for each */
#endif
    {"hw.cputype", CTL_HW, DYN, 0, V_CPUTYPE},
    {"hw.cpusubtype", CTL_HW, DYN, 0, V_CPUSUBTYPE},
    {"hw.cpu64bit_capable", CTL_HW, DYN, 0, V_CPU64},
    {"hw.tbfrequency", CTL_HW, HW_TB_FREQ, 0, V_TBFREQ},
    {"hw.nperflevels", CTL_HW, DYN, 0, V_NPERFLEVELS},
    {"hw.floatingpoint", CTL_HW, HW_FLOATINGPT, 0, V_FLOATINGPT},
    {"kern.ostype", CTL_KERN, KERN_OSTYPE, 0, K_OSTYPE},
    {"kern.osrelease", CTL_KERN, KERN_OSRELEASE, 0, K_OSRELEASE},
    {"kern.osrevision", CTL_KERN, KERN_OSREV, 0, K_OSREV},
    {"kern.version", CTL_KERN, KERN_VERSION, 0, K_VERSION},
    {"kern.osversion", CTL_KERN, KERN_OSVERSION, 0, K_OSVERSION},
    {"kern.osproductversion", CTL_KERN, DYN, 0, K_PRODUCTVERSION},
    {"kern.hostname", CTL_KERN, KERN_HOSTNAME, 0, K_HOSTNAME},
    {"kern.boottime", CTL_KERN, KERN_BOOTTIME, 0, K_BOOTTIME},
    {"kern.maxproc", CTL_KERN, KERN_MAXPROC, 0, K_MAXPROC},
    {"kern.maxfiles", CTL_KERN, KERN_MAXFILES, 0, K_MAXFILES},
    {"kern.argmax", CTL_KERN, KERN_ARGMAX, 0, K_ARGMAX},
    {"kern.posix1version", CTL_KERN, KERN_POSIX1, 0, K_POSIX1},
    {"kern.saved_ids", CTL_KERN, KERN_SAVED_IDS, 0, K_SAVED_IDS},
    {"kern.job_control", CTL_KERN, KERN_JOB_CONTROL, 0, K_JOB_CONTROL},
    {"kern.ngroups", CTL_KERN, KERN_NGROUPS, 0, K_NGROUPS},
    {"kern.maxfilesperproc", CTL_KERN, KERN_MAXFILESPERPROC, 0, K_MAXFILESPERPROC},
    {"kern.maxprocperuid", CTL_KERN, KERN_MAXPROCPERUID, 0, K_MAXPROCPERUID},
    {"kern.ipc.somaxconn", CTL_KERN, KERN_IPC, KIPC_SOMAXCONN, K_SOMAXCONN},
    {"kern.safeboot", CTL_KERN, KERN_SAFEBOOT, 0, K_ZERO},
    {"kern.hv_vmm_present", CTL_KERN, DYN, 0, K_ZERO},
    {"kern.proc.pid", CTL_KERN, KERN_PROC, KERN_PROC_PID, K_PROC_PID},
    {"machdep.cpu.brand_string", CTL_MACHDEP, DYN, 0, M_BRAND},
    {"machdep.cpu.core_count", CTL_MACHDEP, DYN, 0, M_CORES},
    {"machdep.cpu.thread_count", CTL_MACHDEP, DYN, 0, M_THREADS},
    {"machdep.cpu.cores_per_package", CTL_MACHDEP, DYN, 0, M_CORES_PKG},
    {"machdep.cpu.logical_per_package", CTL_MACHDEP, DYN, 0, M_THREADS},
#if defined(__x86_64__)
    {"machdep.cpu.vendor", CTL_MACHDEP, DYN, 0, M_VENDOR},
    {"machdep.cpu.family", CTL_MACHDEP, DYN, 0, M_FAMILY},
    {"machdep.cpu.model", CTL_MACHDEP, DYN, 0, M_MODEL},
    {"machdep.cpu.stepping", CTL_MACHDEP, DYN, 0, M_STEPPING},
    {"machdep.cpu.features", CTL_MACHDEP, DYN, 0, M_FEATURES},
    {"machdep.cpu.leaf7_features", CTL_MACHDEP, DYN, 0, M_LEAF7},
#endif
    {"vm.pagesize", CTL_VM, DYN, 0, V_PAGESIZE32},
    {"vm.loadavg", CTL_VM, VM_LOADAVG, 0, I_LOADAVG},
    {"vm.swapusage", CTL_VM, VM_SWAPUSAGE, 0, I_SWAPUSAGE},
};
#define NENTS (sizeof ents / sizeof ents[0])

/* The fields of hw.perflevelN: the name and its identifier. */
static const char* const level_fields[] = {"physicalcpu",   "physicalcpu_max", "logicalcpu",  "logicalcpu_max",
                                           "l1icachesize",  "l1dcachesize",    "l2cachesize", "cpusperl2",
                                           "name"};
#define NLEVELFIELDS (sizeof level_fields / sizeof level_fields[0])
#define MAXLEVELS MRUN_MAX_PERFLEVELS

/* Numbers of the names that have no fixed one. */
#define DYN_MAIN 0x2000
#define DYN_LEVEL 0x2800
#define DYN_OPT 0x3000

/* Index IDX in the order of ents, then the levels, then the options: the name, MIB and kind of the entry. Returns 0
   when IDX is past the end. */
struct found {
  char name[64];
  int mib[3];
  int n;
  int id, arg;
};

static int nth(int idx, struct found* f) {
  int i = idx;

  if (i < (int)NENTS) {
    const struct ent* e = &ents[i];

    strcpy(f->name, e->name);
    f->mib[0] = e->top;
    f->mib[1] = e->sub ? e->sub : DYN_MAIN + i;
    f->mib[2] = e->sub2;
    f->n = e->sub2 ? 3 : 2;
    f->id = e->id;
    f->arg = 0;
    return 1;
  }

  i -= (int)NENTS;

  if (i < (int)(MAXLEVELS * NLEVELFIELDS)) {
    int lvl = i / (int)NLEVELFIELDS, fld = i % (int)NLEVELFIELDS;
    char* p = f->name;

    strcpy(p, "hw.perflevel");
    p += strlen(p);
    p = put_uint(p, (unsigned)lvl);
    *p++ = '.';
    strcpy(p, level_fields[fld]);
    f->mib[0] = CTL_HW;
    f->mib[1] = DYN_LEVEL + lvl * 16 + fld;
    f->n = 2;
    f->id = P_LEVEL;
    f->arg = lvl * 16 + fld;
    return 1;
  }

  i -= (int)(MAXLEVELS * NLEVELFIELDS);

  if (i < (int)NOPTS) {
    strcpy(f->name, "hw.optional.");
    strcat(f->name, opt_name(i));
    f->mib[0] = CTL_HW;
    f->mib[1] = DYN_OPT + i;
    f->n = 2;
    f->id = O_OPTIONAL;
    f->arg = i;
    return 1;
  }

  return 0;
}

/* A value for the caller: the bytes, and whether a 64-bit number may also be read as an int. */
struct out {
  unsigned char buf[1024];
  size_t len;
  int flex; /* a number of 8 bytes that an int-sized buffer also receives, when it fits */
};

static void put_int(struct out* o, long long v) {
  int i = (int)v;

  memcpy(o->buf, &i, sizeof i);
  o->len = sizeof i;
}

static void put_quad(struct out* o, long long v, int flex) {
  memcpy(o->buf, &v, sizeof v);
  o->len = sizeof v;
  o->flex = flex;
}

static void put_str(struct out* o, const char* s) {
  size_t n = strlen(s) + 1;

  if (n > sizeof o->buf)
    n = sizeof o->buf;
  memcpy(o->buf, s, n);
  o->buf[n - 1] = 0;
  o->len = n;
}

static long long clamp_int(unsigned long long v) {
  return v > 0x7fffffffull ? 0x7fffffffll : (long long)v;
}

/* The perflevel field FLD of level LVL; returns 0 when there is no such level. */
static int level_value(const struct mrun_sysinfo_host* h, int arg, struct out* o) {
  int lvl = arg / 16, fld = arg % 16;
  const struct mrun_perflevel* p;

  if (lvl >= (int)h->nperflevels)
    return 0;

  p = &h->perf[lvl];

  switch (fld) {
    case 0:
    case 1:
      put_int(o, (long long)p->physical);
      break;
    case 2:
    case 3:
      put_int(o, (long long)p->logical);
      break;
    case 4:
      put_quad(o, h->l1i ? (long long)h->l1i : 32768, 1);
      break;
    case 5:
      put_quad(o, h->l1d ? (long long)h->l1d : 32768, 1);
      break;
    case 6:
      put_quad(o, h->l2 ? (long long)h->l2 : 262144, 1);
      break;
    case 7:
      put_int(o, 1);
      break;
    default:
      put_str(o, p->name);
      break;
  }

  return 1;
}

/* The kinfo_proc of a host process: 0, or -1 when there is no such process. Also used by libproc.c. */
__attribute__((visibility("hidden"))) int mrun_fill_kinfo_proc(int pid, struct kinfo_proc* k) {
  struct mrun_proc_info pi;
  long r;

  if (pid == getpid())
    r = mrun_sysinfo(MRUN_SYSINFO_SELF, &pi, sizeof pi, 0);
  else
    r = mrun_sysinfo(MRUN_SYSINFO_PROC, &pi, sizeof pi, pid);

  if (r < 0)
    return -1; /* no such process */

  memset(k, 0, sizeof *k);
  k->kp_proc.p_pid = pid;
  k->kp_proc.p_stat = pi.state == 'Z' ? SZOMB : pi.state == 'T' ? SSTOP : pi.state == 'S' || pi.state == 'D' ? SSLEEP : SRUN;
#if defined(__LP64__)
  k->kp_proc.p_flag = P_LP64; /* no P_TRACED: nothing traces the program */
#endif
  k->kp_proc.p_starttime.tv_sec = (long)pi.start_sec;
  k->kp_proc.p_nice = (signed char)((int)pi.nice - 0x100);
  strncpy(k->kp_proc.p_comm, pi.comm, MAXCOMLEN);
  k->kp_proc.p_comm[MAXCOMLEN] = 0;
  k->kp_eproc.e_ppid = (int)pi.ppid;
  k->kp_eproc.e_pcred.p_ruid = (unsigned)pi.uid;
  k->kp_eproc.e_pcred.p_rgid = (unsigned)pi.gid;
  k->kp_eproc.e_ucred.cr_uid = (unsigned)pi.uid;
  k->kp_eproc.e_ucred.cr_ngroups = 1;
  k->kp_eproc.e_ucred.cr_groups[0] = (unsigned)pi.gid;
  return 0;
}

static void proc_value(int pid, struct out* o) {
  o->len = 0;

  if (mrun_fill_kinfo_proc(pid, (struct kinfo_proc*)o->buf) == 0)
    o->len = sizeof(struct kinfo_proc);
}

/* The features of the CPU do not change, and libunwind of an arm64 program asks for hw.optional.arm.FEAT_SME for every
   frame that it unwinds: hw.optional reads the host once. */
static struct mrun_sysinfo_host features;
static pthread_once_t features_once = PTHREAD_ONCE_INIT;

static void read_features(void) {
  mrun_host_snapshot(&features);
}

/* Fills O for the entry. Returns 0 when it has no value here (ENOENT), else 1. */
static int fetch(int id, int arg, const void* extra, struct out* o) {
  struct mrun_sysinfo_host h;
  char s[512];

  o->flex = 0;

  if (id == O_OPTIONAL) {
    pthread_once(&features_once, read_features);
    put_int(o, opt_value(&features, arg));
    return 1;
  }

  mrun_host_snapshot(&h);

  switch (id) {
    case V_NCPU:
    case V_ACTIVECPU:
    case V_LOGICALCPU:
      put_int(o, (long long)h.ncpu);
      return 1;
    case V_PHYSICALCPU:
      put_int(o, (long long)h.physical);
      return 1;
    case V_PACKAGES:
      put_int(o, 1);
      return 1;
    case V_MEMSIZE:
      put_quad(o, (long long)h.memsize, 0);
      return 1;
    case V_PHYSMEM:
      put_int(o, clamp_int(h.memsize));
      return 1;
    case V_USERMEM:
      put_int(o, clamp_int(h.mem_avail));
      return 1;
    case V_PAGESIZE:
      put_quad(o, getpagesize(), 1);
      return 1;
    case V_PAGESIZE32:
      put_int(o, getpagesize());
      return 1;
    case V_CACHELINE:
      put_quad(o, (long long)h.cacheline, 1);
      return 1;
    case V_L1I:
      put_quad(o, h.l1i ? (long long)h.l1i : 32768, 1); /* the default of a host that does not say */
      return 1;
    case V_L1D:
      put_quad(o, h.l1d ? (long long)h.l1d : 32768, 1); /* the default of a host that does not say */
      return 1;
    case V_L2:
      put_quad(o, h.l2 ? (long long)h.l2 : 262144, 1); /* the default of a host that does not say */
      return 1;
    case V_L3:
      if (!h.l3)
        return 0;
      put_quad(o, (long long)h.l3, 1);
      return 1;
    case V_CPUFREQ:
#if defined(__aarch64__) /* Apple silicon has no such value */
      return 0;
#else
      if (!h.cpu_freq)
        return 0;
      put_quad(o, (long long)h.cpu_freq, 1);
      return 1;
#endif
    case V_BYTEORDER:
      put_int(o, 1234);
      return 1;
    case V_MACHINE:
      put_str(o, ARCH_NAME);
      return 1;
    case V_MODEL:
      put_str(o, MODEL);
      return 1;
    case V_CPUTYPE:
      put_int(o, mrun_cpu_type());
      return 1;
    case V_CPUSUBTYPE:
      put_int(o, mrun_cpu_subtype());
      return 1;
    case V_CPU64:
#if defined(__LP64__)
      put_int(o, 1);
#else
      put_int(o, 0);
#endif
      return 1;
    case V_TBFREQ:
      put_quad(o, TB_FREQUENCY, 1);
      return 1;
    case V_NPERFLEVELS:
      put_int(o, (long long)h.nperflevels);
      return 1;
    case V_FLOATINGPT:
      put_int(o, 1);
      return 1;
    case K_OSTYPE:
      put_str(o, "Darwin");
      return 1;
    case K_OSRELEASE:
      release_string(s);
      put_str(o, s);
      return 1;
    case K_OSREV:
      put_int(o, 199506);
      return 1;
    case K_VERSION:
      version_string(s);
      put_str(o, s);
      return 1;
    case K_OSVERSION:
      build_string(s);
      put_str(o, s);
      return 1;
    case K_PRODUCTVERSION:
      product_version(s);
      put_str(o, s);
      return 1;
    case K_HOSTNAME:
      put_str(o, h.hostname);
      return 1;
    case K_BOOTTIME: {
      struct timeval tv;

      tv.tv_sec = (long)h.boot_sec;
      tv.tv_usec = (int)h.boot_usec;
      memcpy(o->buf, &tv, sizeof tv);
      o->len = sizeof tv;
      return 1;
    }
    case K_MAXPROC:
      put_int(o, h.max_proc > 99999 ? 99999 : (long long)h.max_proc);
      return 1;
    case K_MAXFILES:
      put_int(o, clamp_int(h.max_files));
      return 1;
    case K_MAXFILESPERPROC: {
      struct rlimit limit;

      if (getrlimit(RLIMIT_NOFILE, &limit) || limit.rlim_max > h.max_files)
        limit.rlim_max = h.max_files;
      put_int(o, clamp_int(limit.rlim_max));
      return 1;
    }
    case K_MAXPROCPERUID:
      put_int(o, (h.max_proc > 99999 ? 99999 : (long long)h.max_proc) * 2 / 3);
      return 1;
    case K_SOMAXCONN:
      put_int(o, 128);
      return 1;
    case K_ZERO:
      put_int(o, 0);
      return 1;
    case K_ARGMAX:
      put_int(o, ARG_MAX);
      return 1;
    case K_POSIX1:
      put_int(o, 200112);
      return 1;
    case K_SAVED_IDS:
    case K_JOB_CONTROL:
      put_int(o, 1);
      return 1;
    case K_NGROUPS:
      put_int(o, 16);
      return 1;
    case K_PROC_PID:
      proc_value(*(const int*)extra, o);
      return 1;
    case M_BRAND:
#if defined(__x86_64__)
      x86_brand(s);
      put_str(o, s);
#else
      put_str(o, h.cpu_brand);
#endif
      return 1;
    case M_CORES:
    case M_CORES_PKG:
      put_int(o, (long long)h.physical);
      return 1;
    case M_THREADS:
      put_int(o, (long long)h.ncpu);
      return 1;
#if defined(__x86_64__)
    case M_VENDOR: {
      unsigned r[4];

      cpuid(0, 0, r);
      memcpy(s, &r[1], 4);
      memcpy(s + 4, &r[3], 4);
      memcpy(s + 8, &r[2], 4);
      s[12] = 0;
      put_str(o, s);
      return 1;
    }
    case M_FAMILY:
    case M_MODEL:
    case M_STEPPING: {
      unsigned r[4], fam, mod;

      cpuid(1, 0, r);
      fam = (r[0] >> 8) & 15;
      mod = (r[0] >> 4) & 15;

      if (fam == 15)
        fam += (r[0] >> 20) & 255;
      if (fam == 6 || fam == 15)
        mod |= ((r[0] >> 16) & 15) << 4;

      put_int(o, id == M_FAMILY ? (long long)fam : id == M_MODEL ? (long long)mod : (long long)(r[0] & 15));
      return 1;
    }
    case M_FEATURES: {
      unsigned r[4];

      s[0] = 0;
      cpuid(1, 0, r);
      add_names(s, sizeof s - 1, r[3], feat_edx);
      add_names(s, sizeof s - 1, r[2], feat_ecx);
      put_str(o, s);
      return 1;
    }
    case M_LEAF7: {
      unsigned r[4];

      s[0] = 0;
      cpuid(7, 0, r);
      add_names(s, sizeof s - 1, r[1], feat7_ebx);
      add_names(s, sizeof s - 1, r[2], feat7_ecx);
      put_str(o, s);
      return 1;
    }
#endif
    case I_LOADAVG: {
      struct loadavg la;

      for (int i = 0; i < 3; i++)
        la.ldavg[i] = (fixpt_t)(h.load[i] * 2048 / 1000);
      la.fscale = 2048;
      memcpy(o->buf, &la, sizeof la);
      o->len = sizeof la;
      return 1;
    }
    case I_SWAPUSAGE: {
      struct xsw_usage u;

      memset(&u, 0, sizeof u);
      u.xsu_total = h.swap_total;
      u.xsu_used = h.swap_used;
      u.xsu_avail = h.swap_total - h.swap_used;
      u.xsu_pagesize = (unsigned)getpagesize();
      memcpy(o->buf, &u, sizeof u);
      o->len = sizeof u;
      return 1;
    }
    case P_LEVEL:
      return level_value(&h, arg, o);
  }

  return 0;
}

/* The entry of a name or a MIB. libunwind asks for hw.optional.arm.FEAT_SME whenever it sets up the
   registers of a frame: several hundred times for one exception through a dozen frames. A walk that
   builds every name with nth costs about 24000 instructions per lookup, so names go through a hash table of all
   entries, built on the first lookup, and MIBs of the numbered ranges map to their entry directly. */
#define NALL (NENTS + MAXLEVELS * NLEVELFIELDS + NOPTS)
#define NSLOTS 512u
_Static_assert(NALL <= NSLOTS / 2, "the hash table of the names is too small");
static unsigned short name_slots[NSLOTS]; /* the index of an entry + 1, 0 for a free slot */
static uint32_t name_hashes[NALL];

static uint32_t name_hash(const char* s) { /* FNV-1a */
  uint32_t h = 2166136261u;

  while (*s)
    h = (h ^ (unsigned char)*s++) * 16777619u;
  return h;
}

static void build_name_table(void) {
  struct found f;

  for (int i = 0; nth(i, &f); i++) {
    uint32_t k = name_hash(f.name);

    name_hashes[i] = k;
    while (name_slots[k % NSLOTS])
      k++;
    name_slots[k % NSLOTS] = (unsigned short)(i + 1);
  }
}

static int find_name(const char* name, struct found* f) {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  uint32_t h = name_hash(name);

  pthread_once(&once, build_name_table);

  for (uint32_t k = h; name_slots[k % NSLOTS]; k++) {
    int i = name_slots[k % NSLOTS] - 1;

    if (name_hashes[i] == h && nth(i, f) && !strcmp(f->name, name))
      return 1;
  }

  return 0;
}

/* PID gets the fourth number of kern.proc.pid. */
static int find_mib(const int* mib, unsigned n, struct found* f, int* pid) {
  int i;

  if (n < 2)
    return 0;

  if (n == 2 && mib[0] == CTL_HW) {
    int s = mib[1];

    if (s >= DYN_LEVEL && s < DYN_LEVEL + (int)MAXLEVELS * 16 && (s - DYN_LEVEL) % 16 < (int)NLEVELFIELDS)
      return nth((int)NENTS + (s - DYN_LEVEL) / 16 * (int)NLEVELFIELDS + (s - DYN_LEVEL) % 16, f);
    if (s >= DYN_OPT && s < DYN_OPT + (int)NOPTS)
      return nth((int)(NENTS + MAXLEVELS * NLEVELFIELDS) + s - DYN_OPT, f);
  }

  for (i = 0; i < (int)NENTS; i++) {
    const struct ent* e = &ents[i];
    int sub = e->sub ? e->sub : DYN_MAIN + i;

    if (mib[0] != e->top || mib[1] != sub)
      continue;
    if (e->id == K_PROC_PID) {
      if (n == 4 && mib[2] == e->sub2) {
        *pid = mib[3];
        return nth(i, f);
      }
    } else if (n == (e->sub2 ? 3u : 2u) && (!e->sub2 || mib[2] == e->sub2)) {
      return nth(i, f);
    }
  }

  return 0;
}

/* The process list and the arguments of a process (libproc.c). */
extern int mrun_proc_sysctl(int* mib, u_int n, void* oldp, size_t* oldlenp, const void* newp, int* handled);

static int deliver(struct found* f, const void* extra, void* oldp, size_t* oldlenp, void* newp) {
  struct out o;

  if (!fetch(f->id, f->arg, extra, &o)) {
    errno = ENOENT;
    return -1;
  }

  if (newp) {
    errno = EPERM;
    return -1;
  }

  if (!oldlenp) {
    if (oldp) {
      errno = EFAULT;
      return -1;
    }

    return 0;
  }

  if (!oldp) {
    *oldlenp = o.len;
    return 0;
  }

  if (o.flex && *oldlenp == sizeof(int) && o.len == sizeof(long long)) {
    long long v;

    memcpy(&v, o.buf, sizeof v);

    if (v >= 0 && v <= 0x7fffffffll) {
      int i = (int)v;

      memcpy(oldp, &i, sizeof i);
      return 0;
    }
  }

  if (*oldlenp < o.len) {
    /* A number is all or nothing; a string or structure is cut off. */
    if (o.len != sizeof(int) && o.len != sizeof(long long))
      memcpy(oldp, o.buf, *oldlenp);
    *oldlenp = o.len;
    errno = ENOMEM;
    return -1;
  }

  memcpy(oldp, o.buf, o.len);
  *oldlenp = o.len;
  return 0;
}

int sysctlbyname(const char* name, void* oldp, size_t* oldlenp, void* newp, size_t newlen) {
  struct found f;
  int pid = 0;
  (void)newlen;

  if (!name || !find_name(name, &f)) {
    errno = ENOENT;
    return -1;
  }

  if (f.id == K_PROC_PID) {
    errno = ENOENT; /* it needs the process ID as a fourth number */
    return -1;
  }

  return deliver(&f, &pid, oldp, oldlenp, newp);
}

int sysctlnametomib(const char* name, int* mibp, size_t* sizep) {
  struct found f;

  if (!name || !find_name(name, &f)) {
    errno = ENOENT;
    return -1;
  }

  if (*sizep < (size_t)f.n) {
    errno = ENOMEM;
    return -1;
  }

  memcpy(mibp, f.mib, (size_t)f.n * sizeof(int));
  *sizep = (size_t)f.n;
  return 0;
}

int sysctl(int* name, u_int namelen, void* oldp, size_t* oldlenp, void* newp, size_t newlen) {
  struct found f;
  int pid = 0;

  if (!name || namelen < 1 || namelen > 12) {
    errno = EINVAL;
    return -1;
  }

  /* {CTL_SYSCTL, CTL_SYSCTL_NAME2OID} with the name as the new value: the MIB of a name. */
  if (namelen == 2 && name[0] == 0 && name[1] == 3) {
    char buf[96];
    size_t n;

    if (!newp || newlen == 0 || newlen >= sizeof buf) {
      errno = newp ? ENAMETOOLONG : EINVAL;
      return -1;
    }

    memcpy(buf, newp, newlen);
    buf[newlen] = 0;

    if (!find_name(buf, &f)) {
      errno = ENOENT;
      return -1;
    }

    n = (size_t)f.n * sizeof(int);

    if (oldp && oldlenp) {
      if (*oldlenp < n) {
        errno = ENOMEM;
        return -1;
      }

      memcpy(oldp, f.mib, n);
    }

    if (oldlenp)
      *oldlenp = n;
    return 0;
  }

  {
    int handled = 0;
    int rc = mrun_proc_sysctl(name, namelen, oldp, oldlenp, newp, &handled);

    if (handled)
      return rc;
  }

  if (!find_mib(name, namelen, &f, &pid)) {
    errno = ENOENT;
    return -1;
  }

  return deliver(&f, &pid, oldp, oldlenp, newp);
}

/* ---- uname and the host name ---- */

int gethostname(char* p, size_t n) {
  struct mrun_sysinfo_host h;
  size_t len;

  mrun_host_snapshot(&h);
  len = strlen(h.hostname) + 1;

  if (n < len) {
    errno = ENAMETOOLONG;
    return -1;
  }

  memcpy(p, h.hostname, len);
  return 0;
}

int uname(struct utsname* s) {
  struct mrun_sysinfo_host h;

  mrun_host_snapshot(&h);
  memset(s, 0, sizeof *s);
  strcpy(s->sysname, "Darwin");
  strncpy(s->nodename, h.hostname, sizeof s->nodename - 1);
  release_string(s->release);
  version_string(s->version);
  strcpy(s->machine, ARCH_NAME);
  return 0;
}
