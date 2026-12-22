/* Signals that arrive while a call blocks: the call fails with EINTR, or with SA_RESTART it is restarted where Darwin
   restarts it. A timer, kill from another process and pthread_kill from another thread send the signals. With
   THREADS=1 (environment) another thread exists the whole time, which blocks all signals. Each line is compared with
   the output on macOS 26 (sig-eintr.expected). */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t hits;
static int pfd[2], sfd[2], lfd;
static pid_t child;
static char path[64];
extern char** environ;

static void on_alarm(int sig) {
  (void)sig;
  hits++;
}

/* The handlers of the restart cases make the call able to complete. */
static void feed_pipe(int sig) {
  (void)sig;
  hits++;
  if (write(pfd[1], "x", 1) != 1)
    _exit(90);
}

static void drain_pipe(int sig) {
  char b[4096];
  (void)sig;
  hits++;
  if (read(pfd[0], b, sizeof b) <= 0)
    _exit(91);
}

static void feed_socket(int sig) {
  (void)sig;
  hits++;
  if (send(sfd[1], "y", 1, 0) != 1)
    _exit(92);
}

static void connect_client(int sig) {
  struct sockaddr_un a;
  int c = socket(AF_UNIX, SOCK_STREAM, 0);
  (void)sig;
  hits++;
  memset(&a, 0, sizeof a);
  a.sun_family = AF_UNIX;
  strcpy(a.sun_path, path);
  if (c < 0 || connect(c, (struct sockaddr*)&a, sizeof a) != 0)
    _exit(93);
}

static void kill_child(int sig) {
  (void)sig;
  hits++;
  kill(child, SIGKILL);
}

static void handle(int sig, void (*fn)(int), int flags) {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = fn;
  sa.sa_flags = flags;
  sigemptyset(&sa.sa_mask);
  sigaction(sig, &sa, NULL);
}

static void arm(int ms) {
  struct itimerval t = {{0, 0}, {ms / 1000, (ms % 1000) * 1000}};
  hits = 0;
  setitimer(ITIMER_REAL, &t, NULL);
}

static void disarm(void) {
  struct itimerval t = {{0, 0}, {0, 0}};
  setitimer(ITIMER_REAL, &t, NULL);
}

static void report(const char* what, long r, int e) {
  printf("%-28s r=%ld errno=%s hits=%d\n", what, r, r < 0 ? (e == EINTR ? "EINTR" : strerror(e)) : "-", (int)hits);
  fflush(stdout);
}

static void fresh_pipe(void) {
  close(pfd[0]);
  close(pfd[1]);
  if (pipe(pfd) != 0)
    exit(80);
}

static void test_read(int flags, const char* what) {
  char c;
  long r;
  fresh_pipe();
  handle(SIGALRM, flags ? feed_pipe : on_alarm, flags);
  arm(100);
  r = read(pfd[0], &c, 1);
  report(what, r, errno);
}

/* signal() of Darwin sets SA_RESTART. */
static void test_read_signal(void) {
  char c;
  long r;
  fresh_pipe();
  handle(SIGALRM, on_alarm, 0);
  signal(SIGALRM, feed_pipe);
  arm(100);
  r = read(pfd[0], &c, 1);
  report("read signal()", r, errno);
}

static void test_write(int flags, const char* what) {
  char b[1024] = {0};
  long r;
  fresh_pipe();
  fcntl(pfd[1], F_SETFL, O_NONBLOCK);
  while (write(pfd[1], b, sizeof b) > 0) {
  }
  while (write(pfd[1], b, 1) > 0) {
  }
  fcntl(pfd[1], F_SETFL, 0);
  handle(SIGALRM, flags ? drain_pipe : on_alarm, flags);
  arm(100);
  r = write(pfd[1], b, 1);
  report(what, r, errno);
}

static void test_recv(int flags, const char* what) {
  char c;
  long r;
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, sfd) != 0)
    exit(81);
  handle(SIGALRM, flags ? feed_socket : on_alarm, flags);
  arm(100);
  r = recv(sfd[0], &c, 1, 0);
  report(what, r, errno);
  close(sfd[0]);
  close(sfd[1]);
}

static void test_accept(int flags, const char* what) {
  struct sockaddr_un a;
  long r;
  snprintf(path, sizeof path, "/tmp/sig-eintr-%d", (int)getpid());
  unlink(path);
  lfd = socket(AF_UNIX, SOCK_STREAM, 0);
  memset(&a, 0, sizeof a);
  a.sun_family = AF_UNIX;
  strcpy(a.sun_path, path);
  if (lfd < 0 || bind(lfd, (struct sockaddr*)&a, sizeof a) != 0 || listen(lfd, 4) != 0)
    exit(82);
  handle(SIGALRM, flags ? connect_client : on_alarm, flags);
  arm(100);
  r = accept(lfd, NULL, NULL);
  report(what, r < 0 ? r : 0, errno);
  if (r >= 0)
    close((int)r);
  close(lfd);
  unlink(path);
}

static void test_wait(int flags, const char* what) {
  int st = 0;
  long r;
  char* argv[] = {"sleep", "10", NULL};
  if (posix_spawn(&child, "/bin/sleep", NULL, NULL, argv, environ) != 0)
    exit(83);
  handle(SIGALRM, flags ? kill_child : on_alarm, flags);
  arm(100);
  r = waitpid(child, &st, 0);
  report(what, r < 0 ? r : r == child ? 0 : 1, errno);
  if (r < 0) {
    kill(child, SIGKILL);
    waitpid(child, &st, 0);
  } else {
    printf("%-28s signaled=%d sig=%d\n", "  status", WIFSIGNALED(st), WIFSIGNALED(st) ? WTERMSIG(st) : 0);
  }
}

static void test_poll(int flags, const char* what) {
  struct pollfd p;
  long r;
  fresh_pipe();
  p.fd = pfd[0];
  p.events = POLLIN;
  handle(SIGALRM, flags ? feed_pipe : on_alarm, flags);
  arm(100);
  r = poll(&p, 1, -1);
  report(what, r, errno);
}

static void test_select(int flags, const char* what) {
  fd_set rd;
  long r;
  fresh_pipe();
  FD_ZERO(&rd);
  FD_SET(pfd[0], &rd);
  handle(SIGALRM, flags ? feed_pipe : on_alarm, flags);
  arm(100);
  r = select(pfd[0] + 1, &rd, NULL, NULL, NULL);
  report(what, r, errno);
}

static void test_sleeps(int flags) {
  struct timespec req = {5, 0}, rem = {0, 0};
  long r;
  handle(SIGALRM, on_alarm, flags);
  arm(100);
  r = nanosleep(&req, &rem);
  report(flags ? "nanosleep SA_RESTART" : "nanosleep", r, errno);
  printf("%-28s rem 4..5 s: %d\n", "  rem", rem.tv_sec == 4 || (rem.tv_sec == 5 && rem.tv_nsec == 0));
  arm(100);
  r = usleep(3000000);
  report(flags ? "usleep SA_RESTART" : "usleep", r, errno);
  arm(100);
  r = sleep(5);
  report(flags ? "sleep SA_RESTART" : "sleep", r, 0);
}

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int done_flag;

/* The signal does not end a wait of a condition variable on Darwin: a thread wakes it after 1.5 s. */
static void* waker(void* p) {
  sigset_t all;
  (void)p;
  sigfillset(&all);
  pthread_sigmask(SIG_BLOCK, &all, NULL);
  usleep(1500000);
  pthread_mutex_lock(&mu);
  done_flag = 1;
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);
  return NULL;
}

static void test_cond(void) {
  pthread_t t;
  int r, early;
  handle(SIGALRM, on_alarm, 0);
  done_flag = 0;
  pthread_create(&t, NULL, waker, NULL);
  pthread_mutex_lock(&mu);
  arm(100);
  r = pthread_cond_wait(&cv, &mu);
  early = !done_flag;
  pthread_mutex_unlock(&mu);
  printf("%-28s r=%d hits=%d early=%d\n", "pthread_cond_wait", r, (int)hits, early);
  pthread_join(t, NULL);
}

/* kill from another process: a shell sends SIGUSR1 after 100 ms. */
static void test_kill_read(int flags, const char* what) {
  char c;
  long r;
  int st;
  pid_t k;
  char cmd[64];
  char* argv[] = {"sh", "-c", cmd, NULL};
  fresh_pipe();
  handle(SIGUSR1, flags ? feed_pipe : on_alarm, flags);
  hits = 0;
  snprintf(cmd, sizeof cmd, "sleep 0.1; kill -USR1 %d", (int)getpid());
  if (posix_spawn(&k, "/bin/sh", NULL, NULL, argv, environ) != 0)
    exit(84);
  r = read(pfd[0], &c, 1);
  report(what, r, errno);
  waitpid(k, &st, 0);
}

static pthread_t main_thread;

static void* sender(void* p) {
  sigset_t all;
  (void)p;
  sigfillset(&all);
  pthread_sigmask(SIG_BLOCK, &all, NULL);
  usleep(100000);
  pthread_kill(main_thread, SIGUSR2);
  return NULL;
}

/* pthread_kill from another thread. */
static void test_pthread_kill(int flags, const char* what) {
  pthread_t t;
  char c;
  long r;
  fresh_pipe();
  handle(SIGUSR2, flags ? feed_pipe : on_alarm, flags);
  hits = 0;
  main_thread = pthread_self();
  pthread_create(&t, NULL, sender, NULL);
  r = read(pfd[0], &c, 1);
  report(what, r, errno);
  pthread_join(t, NULL);
}

static volatile int stop_idle;

static void* idle(void* p) {
  sigset_t all;
  (void)p;
  sigfillset(&all);
  pthread_sigmask(SIG_BLOCK, &all, NULL);
  while (!stop_idle)
    usleep(20000);
  return NULL;
}

int main(void) {
  pthread_t it;
  const char* th = getenv("THREADS");

  setvbuf(stdout, NULL, _IOLBF, 0);
  if (pipe(pfd) != 0)
    return 80;
  if (th && *th == '1')
    pthread_create(&it, NULL, idle, NULL);

  test_read(0, "read");
  test_read(SA_RESTART, "read SA_RESTART");
  test_read_signal();
  test_write(0, "write");
  test_write(SA_RESTART, "write SA_RESTART");
  test_recv(0, "recv");
  test_recv(SA_RESTART, "recv SA_RESTART");
  test_accept(0, "accept");
  test_accept(SA_RESTART, "accept SA_RESTART");
  test_wait(0, "waitpid");
  test_wait(SA_RESTART, "waitpid SA_RESTART");
  test_poll(0, "poll");
  test_poll(SA_RESTART, "poll SA_RESTART");
  test_select(0, "select");
  test_select(SA_RESTART, "select SA_RESTART");
  test_sleeps(0);
  test_sleeps(SA_RESTART);
  test_cond();
  test_kill_read(0, "read, kill");
  test_kill_read(SA_RESTART, "read SA_RESTART, kill");
  test_pthread_kill(0, "read, pthread_kill");
  test_pthread_kill(SA_RESTART, "read SA_RESTART, pthr_kill");
  disarm();

  if (th && *th == '1') {
    stop_idle = 1;
    pthread_join(it, NULL);
  }
  printf("end\n");
  return 0;
}
