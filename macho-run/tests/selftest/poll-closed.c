/* poll() without a time limit returns at once for a closed descriptor. */
#include <poll.h>
#include <stdio.h>
#include <unistd.h>

int main(void) {
  int p[2];
  if (pipe(p))
    return 1;
  close(p[0]);
  close(p[1]);
  struct pollfd f = {p[0], POLLIN, 0};
  int n = poll(&f, 1, -1);
  printf("poll: %d %d\n", n, f.revents == POLLNVAL);
  return 0;
}
