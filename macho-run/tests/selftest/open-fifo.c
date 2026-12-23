/* open() of a FIFO waits for the other end without stopping the other threads, and a signal ends the wait. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static char fifo[1024];

static void* reader(void* p) {
  char b[16];
  int fd = open(fifo, O_RDONLY);
  ssize_t n = read(fd, b, sizeof b);
  printf("read %zd\n", n);
  close(fd);
  return p;
}

static void onAlarm(int sig) {
}

int main(int argc, char** argv) {
  setvbuf(stdout, 0, _IONBF, 0);
  snprintf(fifo, sizeof fifo, "%s.fifo", argv[0]);
  unlink(fifo);
  if (mkfifo(fifo, 0600))
    return 1;
  pthread_t t;
  if (pthread_create(&t, 0, reader, 0))
    return 1;
  usleep(100000);
  int fd = open(fifo, O_WRONLY);
  write(fd, "abc", 3);
  close(fd);
  pthread_join(t, 0);
  struct sigaction sa = {0};
  sa.sa_handler = onAlarm;
  sigaction(SIGALRM, &sa, 0);
  alarm(1);
  fd = open(fifo, O_RDONLY);
  printf("alarm: %d %d\n", fd, errno);
  unlink(fifo);
  return 0;
}
