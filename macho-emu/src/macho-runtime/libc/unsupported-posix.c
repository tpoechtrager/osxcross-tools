/* Extended attributes, network interfaces and terminal attributes: the emulator has none of them. The functions fail
   the way a system without the feature does, so that a program that tests for the feature takes its other
   path (no abort). The errno values are those of Darwin, from the SDK headers. */
#include <errno.h>
#include <stdlib.h>
#include <sys/xattr.h>
#include <termios.h>

ssize_t getxattr(const char* path, const char* name, void* value, size_t size, u_int32_t position,
                 int options) {
  (void)path;
  (void)name;
  (void)value;
  (void)size;
  (void)position;
  (void)options;
  errno = ENOTSUP;
  return -1;
}

int setxattr(const char* path, const char* name, const void* value, size_t size,
             u_int32_t position, int options) {
  (void)path;
  (void)name;
  (void)value;
  (void)size;
  (void)position;
  (void)options;
  errno = ENOTSUP;
  return -1;
}

int removexattr(const char* path, const char* name, int options) {
  (void)path;
  (void)name;
  (void)options;
  errno = ENOTSUP;
  return -1;
}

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

/* There are no pseudo-terminals. */
int posix_openpt(int flags) {
  (void)flags;
  errno = ENOTSUP;
  return -1;
}

int grantpt(int fd) {
  (void)fd;
  errno = EBADF;
  return -1;
}

int unlockpt(int fd) {
  (void)fd;
  errno = EBADF;
  return -1;
}
