// The functions that the C library has only as stubs: they fail the way a system without the feature does,
// with the errno values of Darwin (from the SDK headers). The numbers are checked here too. Sockets are in net.c.
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/xattr.h>
#include <termios.h>
#include <unistd.h>

#define FAILS(call, err) do { errno = 0; if ((call) != -1 || errno != (err)) { printf("stubs: %s: errno %d\n", #call, errno); return line; } } while (0)

int main(void) {
  char buf[16], name[16];
  int line = 1;
  struct termios t;
  if (ENOTSUP != 45 || ENOTTY != 25) return 100;
  FAILS(getxattr("/", "user.x", buf, sizeof(buf), 0, 0), ENOTSUP);
  line++;
  FAILS(setxattr("/", "user.x", "v", 1, 0, 0), ENOTSUP);
  line++;
  FAILS(removexattr("/", "user.x", 0), ENOTSUP);
  line++;
  FAILS(tcgetattr(0, &t), ENOTTY);
  line++;
  FAILS(tcsetattr(0, TCSANOW, &t), ENOTTY);
  line++;
  FAILS(posix_openpt(O_RDWR), ENOTSUP);
  line++;
  FAILS(grantpt(-1), EBADF);
  line++;
  FAILS(unlockpt(-1), EBADF);
  line++;
  if (bcmp("abc", "abc", 3) != 0 || bcmp("abc", "abd", 3) == 0 || bcmp("x", "y", 0) != 0) return line;
  (void)name;
  puts("stubs: ok");
  return 0;
}
