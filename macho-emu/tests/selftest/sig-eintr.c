/* Signals that arrive while a call blocks: the call fails with EINTR, or with SA_RESTART it is restarted where Darwin
   restarts it. A timer, kill from another process and pthread_kill from another thread send the signals. With
   THREADS=1 (environment) another thread exists the whole time, which blocks all signals. Each line is compared with
   the output on macOS 26 (sig-eintr.expected). */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <semaphore.h>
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
#include "watchos-processes.h"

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

static sem_t* sem;

/* sem_wait fails with EINTR even after a handler with SA_RESTART: the post would otherwise let it succeed. */
static void post_sem(int sig) {
  (void)sig;
  hits++;
  sem_post(sem);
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

static char sem_name[32];

static void open_sem(void) {
  snprintf(sem_name, sizeof sem_name, "/sig-eintr-%d", (int)getpid());
  sem_unlink(sem_name);
  sem = sem_open(sem_name, O_CREAT | O_EXCL, 0600, 0);
  if (sem == SEM_FAILED)
    exit(85);
}

static void close_sem(void) {
  sem_close(sem);
  sem_unlink(sem_name);
}

static void test_sem(int flags, const char* what) {
  long r;
  open_sem();
  handle(SIGALRM, post_sem, flags);
  arm(100);
  r = sem_wait(sem);
  report(what, r, errno);
  close_sem();
}

static void test_sem_pthread_kill(int flags, const char* what) {
  pthread_t t;
  long r;
  open_sem();
  handle(SIGUSR2, post_sem, flags);
  hits = 0;
  main_thread = pthread_self();
  pthread_create(&t, NULL, sender, NULL);
  r = sem_wait(sem);
  report(what, r, errno);
  pthread_join(t, NULL);
  close_sem();
}

/* Real time: the sleeps of a process whose only thread waits return at once under Unicorn. */
static void spin_ms(long ms) {
  struct timespec a, b;
  clock_gettime(CLOCK_MONOTONIC, &a);
  do
    clock_gettime(CLOCK_MONOTONIC, &b);
  while ((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000 < ms);
}

/* The other process of test_sem_processes. */
static int sem_child(const char* mode, const char* name) {
  sem = sem_open(name, 0);
  if (sem == SEM_FAILED)
    return 3;
  if (!strcmp(mode, "signal-and-post")) {
    char c;
    spin_ms(300);
    kill(getppid(), SIGUSR1);
    if (read(0, &c, 1) != 1) /* the parent has seen the signal */
      return 5;
    return sem_post(sem) ? 1 : 0;
  }
  handle(SIGUSR1, on_alarm, SA_RESTART);
  if (write(1, "", 1) != 1) /* ready for the signal */
    return 4;
  return sem_wait(sem) < 0 && errno == EINTR && hits == 1 ? 0 : 2;
}

static char* self;

static pid_t start_child(const char* mode, int in, int out) {
  pid_t k;
  posix_spawn_file_actions_t fa;
  char* argv[] = {self, (char*)mode, sem_name, NULL};
  posix_spawn_file_actions_init(&fa);
  if (in >= 0)
    posix_spawn_file_actions_adddup2(&fa, in, 0);
  if (out >= 0)
    posix_spawn_file_actions_adddup2(&fa, out, 1);
  if (posix_spawn(&k, self, &fa, NULL, argv, environ) != 0)
    exit(86);
  posix_spawn_file_actions_destroy(&fa);
  return k;
}

/* Between processes: a signal of the child ends the wait of the parent, then the child posts. */
static void test_sem_processes(void) {
  long r;
  int st = 0, ready[2], go[2];
  char c;
  pid_t k;
  open_sem();
  handle(SIGUSR1, on_alarm, SA_RESTART);
  hits = 0;
  if (pipe(go) != 0)
    exit(87);
  k = start_child("signal-and-post", go[0], -1);
  r = sem_wait(sem);
  report("sem_wait, kill from child", r, errno);
  if (write(go[1], "", 1) != 1)
    exit(89);
  r = sem_wait(sem);
  report("sem_wait, post from child", r, errno);
  while (waitpid(k, &st, 0) < 0 && errno == EINTR) {
  }

  /* The other way round: the child waits and the parent sends the signal. */
  if (pipe(ready) != 0)
    exit(87);
  k = start_child("wait", -1, ready[1]);
  close(ready[1]);
  if (read(ready[0], &c, 1) != 1)
    exit(88);
  spin_ms(300);
  kill(k, SIGUSR1);
  spin_ms(500);
  sem_post(sem); /* a wait that goes on would end here with 0 */
  while (waitpid(k, &st, 0) < 0 && errno == EINTR) {
  }
  printf("%-28s exit=%d\n", "sem_wait in the child", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
  close(ready[0]);
  close(go[0]);
  close(go[1]);
  close_sem();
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

int main(int argc, char** argv) {
  pthread_t it;
  const char* th = getenv("THREADS");

  self = argv[0];
  if (argc == 3)
    return sem_child(argv[1], argv[2]);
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
  test_sem(0, "sem_wait");
  test_sem(SA_RESTART, "sem_wait SA_RESTART");
  test_sem_pthread_kill(0, "sem_wait, pthread_kill");
  test_sem_pthread_kill(SA_RESTART, "sem_wait SA_RESTART, pthr_k");
  test_sem_processes();
  disarm();

  if (th && *th == '1') {
    stop_idle = 1;
    pthread_join(it, NULL);
  }
  printf("end\n");
  return 0;
}
