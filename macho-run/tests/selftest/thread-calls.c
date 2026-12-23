/* A thread that makes calls back to back must not keep the others from running: with --native --green-threads a time
   slice must end although the thread is in the loader most of the time. getppid is a bare system call, the others go
   through functions of the C library. Two threads make each call while the main thread sleeps 20 times. */
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static volatile int stop;
static int null, zero;
static FILE* sink;

static void do_getppid(void) { getppid(); }
static void do_write(void) { write(null, "x", 1); }
static void do_read(void) {
  char c;
  read(zero, &c, 1);
}
static void do_lseek(void) { lseek(zero, 0, SEEK_CUR); }
static void do_time(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
}
static void do_stdio(void) {
  fputc('x', sink);
  fflush(sink);
}

static void* busy(void* p) {
  void (*call)(void) = (void (*)(void))p;
  while (!stop)
    call();
  return NULL;
}

int main(void) {
  static const struct {
    const char* name;
    void (*call)(void);
  } calls[] = {{"getppid", do_getppid}, {"write", do_write}, {"read", do_read},
               {"lseek", do_lseek},     {"gettimeofday", do_time}, {"stdio", do_stdio}};

  setvbuf(stdout, NULL, _IOLBF, 0);
  null = open("/dev/null", O_WRONLY);
  zero = open("/dev/zero", O_RDONLY);
  sink = fopen("/dev/null", "w");
  if (null < 0 || zero < 0 || !sink)
    return 80;

  for (unsigned i = 0; i < sizeof calls / sizeof *calls; i++) {
    pthread_t t[2];
    stop = 0;
    for (int k = 0; k < 2; k++)
      if (pthread_create(&t[k], NULL, busy, (void*)calls[i].call) != 0)
        return 81;
    for (int k = 0; k < 20; k++)
      usleep(1000);
    stop = 1;
    for (int k = 0; k < 2; k++)
      pthread_join(t[k], NULL);
    printf("%s ok\n", calls[i].name);
  }
  return 0;
}
