/* Network interfaces: the emulator has none of them. The functions fail
   the way a system without the feature does, so that a program that tests for the feature takes its other
   path (no abort). The errno values are those of Darwin, from the SDK headers. */
#include <errno.h>
#include <termios.h>

/* There are no network interfaces. */
int getifaddrs(void** list) {
  (void)list;
  errno = ENOTSUP;
  return -1;
}

void freeifaddrs(void* list) {
  (void)list;
}

unsigned if_nametoindex(const char* name) {
  (void)name;
  errno = ENXIO;
  return 0;
}
