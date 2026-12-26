/* Terminals: isatty and the window size, stdio buffering on a terminal, password input. */
//--- terminal.c
/* isatty, TIOCGWINSZ and the attributes. "none": standard input, output and error are not terminals (and a file that
   the program opens is not one). "tty ROWS COLS": all three are a terminal of that size.
   Exit status 0, or the number of the failed check. */
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static int not_a_terminal(int fd, int err) {
  struct winsize ws;
  struct termios t;

  errno = 0;
  if (isatty(fd) != 0 || errno != err)
    return 1;
  errno = 0;
  if (ioctl(fd, TIOCGWINSZ, &ws) != -1 || errno != err)
    return 1;
  errno = 0;
  if (ioctl(fd, TIOCGETA, &t) != -1 || errno != err)
    return 1;
  errno = 0;
  if (tcgetattr(fd, &t) != -1 || errno != err)
    return 1;
  return 0;
}

int main(int argc, char** argv) {
  struct winsize ws;
  struct termios t;
  int fd, i;

  if (argc < 2)
    return 100;

  fd = open("/dev/null", O_RDONLY);
  if (fd < 0 || not_a_terminal(fd, ENOTTY))
    return 1;
  if (not_a_terminal(-1, EBADF) || not_a_terminal(99, EBADF))
    return 2;

  if (!strcmp(argv[1], "none")) {
    for (i = 0; i < 3; i++)
      if (not_a_terminal(i, ENOTTY))
        return 3 + i;
    return 0;
  }

  if (strcmp(argv[1], "tty") || argc != 4)
    return 100;

  for (i = 0; i < 3; i++) {
    memset(&ws, 0xff, sizeof ws);
    if (isatty(i) != 1)
      return 10 + i;
    if (ioctl(i, TIOCGWINSZ, &ws) != 0 || ws.ws_row != atoi(argv[2]) || ws.ws_col != atoi(argv[3]))
      return 20 + i;
    if (tcgetattr(i, &t) != 0 || !(t.c_lflag & ICANON))
      return 30 + i;
    if (ioctl(i, TIOCGETA, &t) != 0)
      return 40 + i;
  }

  if (tcsetattr(0, TCSANOW, &t) != 0)
    return 50;
  return 0;
}
//--- stdio-tty.c
/* The buffering of stdout and the order of its output with write and stderr. The harness runs this program once
   with a pipe and once with a terminal, and with an input that ends at once. A pipe gets "12E3one two\nthree45P"
   (stdout is written out at fflush and at exit), a terminal "1one two\n2E3three4P5" (stdout is written out at each
   newline, and before the program reads from the terminal). Standard error is not buffered. */
#include <stdio.h>
#include <unistd.h>

int main(void) {
  char line[8];

  printf("one");
  write(1, "1", 1);
  printf(" two\n");
  write(1, "2", 1);
  printf("three");
  fputs("E", stderr);
  write(1, "3", 1);
  fflush(stdout);
  write(1, "4", 1);
  printf("P");
  fgets(line, sizeof line, stdin);
  write(1, "5", 1);
  return 0;
}
//--- tty-password.c
/* readpassphrase and getpass on a terminal, for tests/tty-host.py: "secret" must not be echoed. */
#include <pwd.h>
#include <readpassphrase.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char** argv) {
  char buf[64];
  const char* p;

  if (argc > 1 && !strcmp(argv[1], "getpass"))
    p = getpass("Pass:");
  else
    p = readpassphrase("Pass:", buf, sizeof buf, RPP_ECHO_OFF | RPP_REQUIRE_TTY);
  if (!p || strcmp(p, "secret"))
    return 1;
  write(1, "ok\n", 3);
  return 0;
}
