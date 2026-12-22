// A program that links libutil (libuv does): it must load. openpty works on macOS and fails in the emulator, so only
// the call itself is made.
#include <util.h>
#include <termios.h>

int main(void) {
  int m, s;

  if (openpty(&m, &s, 0, 0, 0) == 0) {
    login_tty(s);
  }
  return 0;
}
