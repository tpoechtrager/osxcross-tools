#include "core/cpu-features.h"
#include <cctype>
#include <cstdlib>
#include <cstring>
#ifdef __linux__
#include <sys/auxv.h>
#include <sys/personality.h>
#endif

#if defined(__linux__) && defined(__aarch64__)
namespace {

// MACHO_RUN_TEST_CPU_WITHOUT=aarch32,pauth: for the tests only, features that the loader treats as missing.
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
