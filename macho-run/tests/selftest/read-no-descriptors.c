// A program whose limit does not allow any further descriptor: a read that waits, and suspend, signal and fork beside a
// thread that makes no calls. The same in a child, whose helper the loader watches in another way.
#include <mach/mach.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

static int fds[2];
static volatile int stop, signals;
static volatile unsigned long rounds;

static void* writer(void* arg) {
  usleep(300000);
  write(fds[1], "x", 1);
  return arg;
}

static void* busy(void* arg) {
  while (!stop)
    rounds++;
  return arg;
}

static void count(int sig) {
  (void)sig;
  signals++;
}

static void untilItRuns(void) {
  const unsigned long before = rounds;
  while (rounds == before)
    usleep(1000);
}

static int run(void) {
  pthread_t t;
  char c = 0;
  int st;

  if (pthread_create(&t, NULL, writer, NULL) != 0)
    return 3;
  if (read(fds[0], &c, 1) != 1 || c != 'x' || pthread_join(t, NULL) != 0)
    return 4;

  signals = stop = 0;
  if (pthread_create(&t, NULL, busy, NULL) != 0)
    return 5;
  untilItRuns();
  const mach_port_t port = pthread_mach_thread_np(t);
  if (thread_suspend(port) != KERN_SUCCESS)
    return 6;
  const unsigned long now = rounds;
  usleep(20000);
  if (rounds != now || thread_resume(port) != KERN_SUCCESS)
    return 7;
  untilItRuns();

  if (pthread_kill(t, SIGUSR1) != 0)
    return 8;
  while (!signals)
    usleep(1000);

  pid_t pid = fork();
  if (pid == 0)
    _exit(0);
  if (pid < 0 || waitpid(pid, &st, 0) != pid || st != 0)
    return 9;
  untilItRuns();
  stop = 1;
  return pthread_join(t, NULL) != 0 ? 10 : 0;
}

int main(void) {
  struct rlimit l;
  int r, st;

  signal(SIGUSR1, count);
  if (pipe(fds) != 0 || getrlimit(RLIMIT_NOFILE, &l) != 0)
    return 1;
  l.rlim_cur = 0;
  if (setrlimit(RLIMIT_NOFILE, &l) != 0)
    return 2;
  if ((r = run()) != 0)
    return r;

  pid_t pid = fork();
  if (pid == 0)
    _exit(run());
  if (pid < 0 || waitpid(pid, &st, 0) != pid || st != 0) {
    printf("read-no-descriptors: the child ends with status %#x\n", st);
    return 11;
  }
  puts("read-no-descriptors: ok");
  return 0;
}
