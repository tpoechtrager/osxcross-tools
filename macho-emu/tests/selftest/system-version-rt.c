/* __isOSVersionAtLeast of compiler-rt (lib/builtins/os_version_check.c), which objects of older compilers call: it reads
   SystemVersion.plist with CoreFoundation. The arguments are the version that the program sees. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

extern int32_t __isOSVersionAtLeast(int32_t major, int32_t minor, int32_t subminor);

int main(int argc, char** argv) {
  if (argc != 4)
    return 2;
  int major = atoi(argv[1]), minor = atoi(argv[2]), patch = atoi(argv[3]);
  int ok = __isOSVersionAtLeast(major, minor, patch) && __isOSVersionAtLeast(major - 1, 99, 0) &&
           !__isOSVersionAtLeast(major, minor, patch + 1) && !__isOSVersionAtLeast(major + 1, 0, 0);

  printf("system-version-rt: %s\n", ok ? "ok" : "wrong version");
  return !ok;
}
