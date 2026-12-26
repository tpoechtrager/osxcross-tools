//--- stdio-darwin.c
/* stdio on error paths (a failed flush, fdopen with a mode that the descriptor does not have), popen in both
   directions and more than 64 atexit handlers. The .expected file is the output on macOS 27. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int handlers;

static void count(void) {
  handlers++;
}

static void report(void) {
  printf("%d handlers\n", handlers);
  fflush(stdout);
}

int main(void) {
  int p[2], n, fd;
  char buf[70000];
  FILE* f;

  signal(SIGPIPE, SIG_IGN);

  pipe(p);
  close(p[0]);
  f = fdopen(p[1], "w");
  fputs("text", f);
  n = fflush(f);
  printf("fflush %d %s\n", n, strerror(errno));
  errno = 0;
  n = fclose(f);
  printf("fclose %d %s\n", n, strerror(errno));

  /* The data that a full pipe does not take stays in the buffer. */
  pipe(p);
  fcntl(p[1], F_SETFL, O_NONBLOCK);
  while (write(p[1], buf, sizeof buf) > 0)
    ;
  while (write(p[1], buf, 1) > 0)
    ;
  f = fdopen(p[1], "w");
  fputs("kept", f);
  n = fflush(f);
  printf("fflush %d %s\n", n, strerror(errno));
  fcntl(p[0], F_SETFL, O_NONBLOCK);
  while (read(p[0], buf, sizeof buf) > 0)
    ;
  printf("fflush %d\n", fflush(f));
  n = (int)read(p[0], buf, sizeof buf);
  printf("%.*s\n", n > 0 ? n : 0, buf);
  fclose(f);
  close(p[0]);

  fd = open("/dev/null", O_RDONLY);
  errno = 0;
  f = fdopen(fd, "w");
  printf("fdopen w %d %s\n", f != NULL, strerror(errno));
  errno = 0;
  f = fdopen(fd, "r+");
  printf("fdopen r+ %d %s\n", f != NULL, strerror(errno));
  f = fdopen(fd, "r");
  printf("fdopen r %d\n", f != NULL);

  f = popen("read x; echo got $x", "r+");
  if (f) {
    fputs("line\n", f);
    fflush(f);
    printf("popen %s", fgets(buf, sizeof buf, f) ? buf : "nothing\n");
    printf("pclose %d\n", pclose(f));
  }

  atexit(report);
  for (n = 0; n < 200; n++)
    if (atexit(count))
      break;
  printf("%d registered\n", n);
  fflush(stdout);
  return 0;
}
//--- stdio-darwin.expected
fflush -1 Broken pipe
fclose -1 Broken pipe
fflush -1 Resource temporarily unavailable
fflush 0
kept
fdopen w 0 Invalid argument
fdopen r+ 0 Invalid argument
fdopen r 1
popen got line
pclose 0
200 registered
200 handlers
