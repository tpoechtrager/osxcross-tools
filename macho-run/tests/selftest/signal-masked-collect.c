// A signal of a timer that fires once reaches the only thread that takes it, which waits on a condition variable, while
// the others block it and wait in calls of the host.
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/select.h>
#include <sys/time.h>
#include <unistd.h>

#define ROUNDS 300

static int taken[2], nothing[2];
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t never = PTHREAD_COND_INITIALIZER;

static void handler(int sig) {
  (void)sig;
  (void)write(taken[1], "x", 1);
}

static void *reader(void *arg) {
  char c;
  (void)read(nothing[0], &c, 1);
  return arg;
}

static void *waiter(void *arg) {
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGALRM);
  pthread_sigmask(SIG_UNBLOCK, &set, 0);
  pthread_mutex_lock(&mutex);
  for (;;)
    pthread_cond_wait(&never, &mutex);
  return arg;
}

int main(void) {
  struct sigaction sa = {0};
  sa.sa_handler = handler;
  sigaction(SIGALRM, &sa, 0);
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGALRM);
  pthread_sigmask(SIG_BLOCK, &set, 0);
  pthread_t a, b;
  if (pipe(taken) || pipe(nothing) || pthread_create(&a, 0, reader, 0) || pthread_create(&b, 0, waiter, 0))
    return 2;
  usleep(20000);

  for (int i = 0; i < ROUNDS; i++) {
    struct itimerval once = {{0, 0}, {0, 500 + i % 7 * 100}};
    setitimer(ITIMER_REAL, &once, 0);
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(taken[0], &fds);
    struct timeval limit = {2, 0};
    char c;
    if (select(taken[0] + 1, &fds, 0, 0, &limit) != 1 || read(taken[0], &c, 1) != 1) {
      printf("signal-masked-collect: round %d: the signal was not taken\n", i);
      return 1;
    }
  }
  printf("signal-masked-collect: ok\n");
  return 0;
}
