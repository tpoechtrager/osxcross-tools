/* tcgetpgrp and tcsetpgrp on a pseudo terminal that is not the controlling terminal of the process, and on other
   descriptors. The expected output is what macOS 26 prints. */
#include <errno.h>
#include <stdio.h>
#include <unistd.h>
#include <util.h>

static void show(const char* what, int r) {
  printf("%s: %d errno %d\n", what, r, r < 0 ? errno : 0);
}

int main(void) {
  int m, s, p[2];

  openpty(&m, &s, NULL, NULL, NULL);
  errno = 0;
  show("tcgetpgrp slave", (int)tcgetpgrp(s));
  errno = 0;
  show("tcsetpgrp slave", tcsetpgrp(s, getpgrp()));
  errno = 0;
  show("tcgetpgrp bad descriptor", (int)tcgetpgrp(999));
  pipe(p);
  errno = 0;
  show("tcgetpgrp pipe", (int)tcgetpgrp(p[0]));
  errno = 0;
  show("tcsetpgrp pipe", tcsetpgrp(p[0], getpgrp()));
  return 0;
}
