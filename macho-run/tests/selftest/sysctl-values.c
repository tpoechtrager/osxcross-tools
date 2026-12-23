/* Names of sysctl that programs ask for limits and the kind of machine: the size of the value and whether it is above 0.
   The .expected file is the output on macOS 27. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/sysctl.h>

int main(void) {
  static const char* const names[] = {"kern.maxfilesperproc", "kern.maxprocperuid", "kern.ipc.somaxconn", "kern.safeboot",
                                      "kern.hv_vmm_present", "hw.memsize_usable", "vm.pagesize"};

  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    long long value = 0;
    size_t size = sizeof value;

    if (sysctlbyname(names[i], &value, &size, NULL, 0))
      printf("%s: %s\n", names[i], strerror(errno));
    else
      printf("%s: size %d, set %d\n", names[i], (int)size, value > 0);
  }

  return 0;
}
