// A program that links libutil (libuv does): it must load. The functions are in libSystem and tested in
// pty.c.
#include <util.h>
#include <termios.h>

int main(void) {
  int m, s;

  if (openpty(&m, &s, 0, 0, 0) == 0) {
    login_tty(s);
  }
  return 0;
}
