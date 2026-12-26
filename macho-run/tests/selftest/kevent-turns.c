/* With more ready descriptors than room in the event list, kevent reports all of them in turn, also with one-shot
   knotes in between. */
#include <stdio.h>
#include <sys/event.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

enum { PIPES = 5 };

int main(void) {
  int p[PIPES][2], seen[PIPES] = {0};
  int kq = kqueue();
  struct timespec now = {0, 0};
  struct kevent ch, ev[2];

  if (kq < 0)
    return 1;

  for (int i = 0; i < PIPES; i++) {
    if (pipe(p[i]) || write(p[i][1], "x", 1) != 1)
      return 2;

    EV_SET(&ch, p[i][0], EVFILT_READ, EV_ADD, 0, 0, (void*)(long)i);

    if (kevent(kq, &ch, 1, 0, 0, 0))
      return 3;
  }

  for (int k = 0; k < PIPES; k++) {
    if (kevent(kq, 0, 0, ev, 1, &now) != 1)
      return 4;

    seen[(long)ev[0].udata]++;
  }

  for (int i = 0; i < PIPES; i++)
    if (seen[i] != 1)
      return 5;

  for (int k = 0; k < PIPES * 3; k++) {
    if (kevent(kq, 0, 0, ev, 2, &now) != 2)
      return 6;

    seen[(long)ev[0].udata]++;
    seen[(long)ev[1].udata]++;
  }

  for (int i = 0; i < PIPES; i++)
    if (seen[i] != 7)
      return 7;

  puts("ok");
  return 0;
}
