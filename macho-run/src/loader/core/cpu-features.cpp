#include "core/cpu-features.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#ifdef __linux__
#include <sys/auxv.h>
#include <sys/personality.h>
#ifdef __x86_64__
#include <cpuid.h>
#endif
#endif

#ifdef __linux__
namespace {

// MACHO_RUN_TEST_CPU_WITHOUT=lse,avx2,aarch32,pauth: for the tests only, features that the loader treats as missing.
bool removedForTest(const char* name) {
  const char* list = getenv("MACHO_RUN_TEST_CPU_WITHOUT");

  while (list && *list) {
    const size_t n = strcspn(list, ",");
    bool same = n == strlen(name);

    for (size_t i = 0; same && i < n; i++) {
      same = tolower((unsigned char)list[i]) == tolower((unsigned char)name[i]);
    }

    if (same) {
      return true;
    }

    list += n + (list[n] == ',');
  }

  return false;
}

} // namespace
#endif

bool hostHasAarch32() {
#if defined(__linux__) && defined(__aarch64__)
  // arm64 Linux refuses the 32-bit personality on a CPU without AArch32 at EL0.
  const int old = personality(0xffffffff);
  const bool has = old >= 0 && personality(PER_LINUX32) >= 0;

  if (old >= 0) {
    personality((unsigned long)old);
  }

  return has && !removedForTest("aarch32");
#else
  return false;
#endif
}

bool hostHasPauth() {
#if defined(__linux__) && defined(__aarch64__)
  return (getauxval(AT_HWCAP) & (1ul << 30)) && !removedForTest("pauth"); // HWCAP_PACA
#else
  return false;
#endif
}

std::vector<std::string> missingArm64Features() {
  std::vector<std::string> missing;
#if defined(__linux__) && defined(__aarch64__)
  // The bits of AT_HWCAP (asm/hwcap.h), which older headers do not all define.
  static const struct {
    const char* name;
    unsigned long bits;
  } features[] = {{"LSE", 1ul << 8},    {"RDM", 1ul << 12},   {"FP16", 1ul << 9 | 1ul << 10},
                  {"FHM", 1ul << 23},   {"DotProd", 1ul << 20}, {"RCpc", 1ul << 15},
                  {"FCMA", 1ul << 14},  {"JSCVT", 1ul << 13}, {"SHA3", 1ul << 17}};
  const unsigned long caps = getauxval(AT_HWCAP);

  for (const auto& f : features) {
    if ((caps & f.bits) != f.bits || removedForTest(f.name)) {
      missing.push_back(f.name);
    }
  }
#endif
  return missing;
}

std::vector<std::string> missingHaswellFeatures() {
  std::vector<std::string> missing;
#if defined(__linux__) && defined(__x86_64__)
  unsigned a, b, c1 = 0, d, b7 = 0, c81 = 0;

  if (!__get_cpuid(1, &a, &b, &c1, &d)) {
    c1 = 0;
  }

  if (__get_cpuid_max(0, nullptr) >= 7) {
    unsigned c;
    __cpuid_count(7, 0, a, b7, c, d);
  }

  if (!__get_cpuid(0x80000001, &a, &b, &c81, &d)) {
    c81 = 0;
  }

  // AVX also needs the kernel to save the YMM registers (OSXSAVE, XCR0 bits 1 and 2).
  bool ymm = false;

  if (c1 & (1u << 27)) {
    uint32_t lo, hi;
    __asm__ volatile(".byte 0x0f, 0x01, 0xd0" : "=a"(lo), "=d"(hi) : "c"(0)); // xgetbv
    ymm = (lo & 6) == 6;
  }

  const struct {
    const char* name;
    bool present;
  } features[] = {{"AVX", ymm && (c1 & (1u << 28))},  {"AVX2", ymm && (b7 & (1u << 5))},
                  {"FMA", ymm && (c1 & (1u << 12))},  {"F16C", ymm && (c1 & (1u << 29))},
                  {"BMI1", (b7 & (1u << 3)) != 0},    {"BMI2", (b7 & (1u << 8)) != 0},
                  {"LZCNT", (c81 & (1u << 5)) != 0},  {"MOVBE", (c1 & (1u << 22)) != 0}};

  for (const auto& f : features) {
    if (!f.present || removedForTest(f.name)) {
      missing.push_back(f.name);
    }
  }
#endif
  return missing;
}

std::string listFeatures(const std::vector<std::string>& names) {
  std::string s;

  for (size_t i = 0; i < names.size(); i++) {
    s += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
  }

  return s;
}

const char* a64Feature(uint32_t insn) {
  static const struct {
    uint32_t mask, value;
    const char* name;
  } patterns[] = {
      // Before LSE: the encodings of LDAPR lie among those of the atomic memory operations.
      {0x3ffffc00, 0x38bfc000, "RCpc"},
      {0x3f200c00, 0x19000000, "RCpc2"},
      {0x3f200c00, 0x38200000, "LSE"},
      {0x3fa07c00, 0x08a07c00, "LSE"}, // cas
      {0xbfa07c00, 0x08207c00, "LSE"}, // casp
      {0xbf20f400, 0x2e008400, "RDM"},
      {0xff20f400, 0x7e008400, "RDM"},
      {0xbf00d400, 0x2f00d000, "RDM"},
      {0xff00d400, 0x7f00d000, "RDM"},
      {0x9fe0fc00, 0x0e809400, "DotProd"},
      {0x9fc0f400, 0x0f80e000, "DotProd"},
      {0xbf20e400, 0x2e00c400, "FCMA"},
      {0xbf20ec00, 0x2e00e400, "FCMA"},
      {0xbf009400, 0x2f001000, "FCMA"},
      {0xfffffc00, 0x1e7e0000, "JSCVT"},
      {0xffe08000, 0xce000000, "SHA3"}, // eor3
      {0xffe08000, 0xce200000, "SHA3"}, // bcax
      {0xffe0fc00, 0xce608c00, "SHA3"}, // rax1
      {0xffe00000, 0xce800000, "SHA3"}, // xar
      {0xbf60fc00, 0x0e20ec00, "FHM"},
      {0xbf60fc00, 0x2e20cc00, "FHM"},
      {0xbfc0b400, 0x0f800000, "FHM"},
      {0xbfc0b400, 0x2f808000, "FHM"},
      {0xffff7c00, 0x1ee24000, ""}, // fcvt from half precision is in every ARMv8 CPU
      {0x7fc00000, 0x1ec00000, "FP16"},
      {0xffc00000, 0x1fc00000, "FP16"},
      {0x9f60c400, 0x0e400400, "FP16"},
      {0xdf60c400, 0x5e400400, "FP16"},
      {0x9f7e0c00, 0x0e780800, "FP16"},
      {0xdf7e0c00, 0x5e780800, "FP16"},
      {0xbf7fcc00, 0x0e30c800, "FP16"},
      {0xff7e0c00, 0x5e300800, "FP16"},
      {0xbfc0b400, 0x0f001000, "FP16"},
      {0x9fc0f400, 0x0f009000, "FP16"},
      {0xffc0b400, 0x5f001000, "FP16"},
      {0xdfc0f400, 0x5f009000, "FP16"},
      {0xbff8fc00, 0x0f00fc00, "FP16"},
  };

  for (const auto& p : patterns) {
    if ((insn & p.mask) == p.value) {
      return p.name;
    }
  }

  return "";
}

std::string x86Feature(const uint8_t* insn, const std::vector<std::string>& missing) {
  int i = 0;
  bool repeat = false;

  // Legacy prefixes and REX.
  while (i < 4 && (insn[i] == 0x66 || insn[i] == 0xf2 || insn[i] == 0xf3 || (insn[i] & 0xf0) == 0x40)) {
    repeat = repeat || insn[i] == 0xf2 || insn[i] == 0xf3;
    i++;
  }

  if (insn[i] == 0x62) {
    return "AVX-512";
  }

  // VEX: AVX, AVX2, FMA, F16C, BMI1 and BMI2. Name all of those that the host lacks.
  if (insn[i] == 0xc4 || insn[i] == 0xc5) {
    std::vector<std::string> vex;

    for (const std::string& m : missing) {
      if (m != "LZCNT" && m != "MOVBE") {
        vex.push_back(m);
      }
    }

    return listFeatures(vex);
  }

  if (!repeat && insn[i] == 0x0f && insn[i + 1] == 0x38 && (insn[i + 2] & 0xfe) == 0xf0 &&
      std::find(missing.begin(), missing.end(), "MOVBE") != missing.end()) {
    return "MOVBE";
  }

  return "";
}
