//--- version-min-macos.c
/* A program for macOS 10.13 has LC_VERSION_MIN_MACOSX instead of LC_BUILD_VERSION and takes the macOS runtime, not
   that of the iOS simulator. Only the former reports the version of the loader's MACHO_RUN_OS_VERSION. */
#include <stdio.h>
#include <sys/sysctl.h>

int main(void)
{
  char version[32] = "";
  size_t size = sizeof version;
  if (sysctlbyname("kern.osproductversion", version, &size, 0, 0)) {
    perror("sysctlbyname");
    return 1;
  }
  puts(version);
  return 0;
}
//--- version-min-macos.expected
12.3
