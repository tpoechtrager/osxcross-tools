/* A thread waits in the system for something that only another thread or a child does later. The other threads run
   meanwhile, the clock follows the time of the host, and signals, close and fork work as usual. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/file.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(c)                                                                                 \
  do {                                                                                           \
    if (!(c)) {                                                                                  \
      printf("thread-waits: line %d failed, errno %d, case %s\n", __LINE__, errno, cases[what].name); \
      exit(1);                                                                                   \
    }                                                                                            \
  } while (0)

enum { SIZE = 1 << 20, LATER = 60000 };

struct item {
  const char* name;
  void (*prepare)(void);
  void (*waits)(void); /* in the thread that waits */
  void (*later)(void); /* in the other one */
};

extern const struct item cases[];
static int what, fds[2], other = -1, id;
static pid_t child;
static pthread_t waiter;
static char *out, *in, path[64], path2[64];
static volatile int handled;

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static void make_pipe(void) { CHECK(pipe(fds) == 0); }
static void make_sockets(void) { CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0); }

static void read_all(void) {
  size_t n = 0;

  while (n < SIZE) {
    ssize_t k = read(fds[0], in + n, SIZE - n);
    CHECK(k > 0);
    n += k;
  }

  CHECK(memcmp(in, out, SIZE) == 0);
}

static void write_all(void) { CHECK(write(fds[1], out, SIZE) == SIZE); }
static void send_all(void) { CHECK(send(fds[1], out, SIZE, 0) == SIZE); }

static void receive_all(void) { CHECK(recv(fds[0], in, 8, MSG_WAITALL) == 8 && memcmp(in, "abcdefgh", 8) == 0); }

static void send_parts(void) {
  CHECK(write(fds[1], "abcd", 4) == 4);
  usleep(LATER);
  CHECK(write(fds[1], "efgh", 4) == 4);
}

static void receive_timeout(void) {
  struct timeval tv = {20, 0};
  CHECK(setsockopt(fds[0], SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) == 0);
  CHECK(recv(fds[0], in, 1, 0) == 1);
  tv.tv_sec = 0;
  tv.tv_usec = 50000;
  CHECK(setsockopt(fds[0], SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) == 0);
  double t = now();
  CHECK(recv(fds[0], in, 1, 0) == -1 && errno == EAGAIN);
  CHECK(now() - t > 0.04);
}

static void write_one(void) { CHECK(write(fds[1], "x", 1) == 1); }
static void read_one(void) { CHECK(read(fds[0], in, 1) == 1); }

static void two_files(void) {
  fds[0] = open(path, O_RDWR | O_CREAT, 0600);
  fds[1] = open(path, O_RDWR);
  CHECK(fds[0] >= 0 && fds[1] >= 0);
}

static void lock_first(void) {
  two_files();
  CHECK(flock(fds[0], LOCK_EX) == 0);
}

static void lock_second(void) { CHECK(flock(fds[1], LOCK_EX) == 0); }
static void unlock_first(void) { CHECK(flock(fds[0], LOCK_UN) == 0); }

static void open_locked(void) {
  other = open(path, O_RDWR | O_EXLOCK);
  CHECK(other >= 0);
}

static void child_locks(void) {
  int p[2];
  two_files();
  CHECK(pipe(p) == 0);
  child = fork();
  CHECK(child >= 0);

  if (!child) {
    struct flock l = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
    char c;
    close(p[0]);
    _exit(fcntl(fds[0], F_SETLK, &l) == 0 && write(p[1], "x", 1) == 1 && usleep(3 * LATER) == 0 ? 7 : 1);
  }

  close(p[1]);
  CHECK(read(p[0], in, 1) == 1);
  close(p[0]);
}

static void lock_record(void) {
  struct flock l = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
  double t = now();
  int st;

  CHECK(fcntl(fds[0], F_SETLKW, &l) == 0);
  CHECK(now() - t < 10);
  CHECK(waitpid(child, &st, 0) == child && WEXITSTATUS(st) == 7);
}

static void wait_child(void) {
  int st;
  CHECK(wait(&st) == child && WEXITSTATUS(st) == 7);
}

/* The program sleeps in short steps while the other thread waits: no time may be skipped. */
static void sleeps(void) {
  time_t t = time(0);

  for (int i = 0; i < 10; i++) {
    usleep(1000);
  }

  CHECK(time(0) - t < 10);
}

static void make_fifo(void) { CHECK(mkfifo(path2, 0600) == 0); }

static void open_reader(void) {
  fds[0] = open(path2, O_RDONLY);
  CHECK(fds[0] >= 0);
}

static void open_writer(void) {
  fds[1] = open(path2, O_WRONLY);
  CHECK(fds[1] >= 0);
}

static void make_queue(void) { CHECK((id = msgget(IPC_PRIVATE, 0600 | IPC_CREAT)) >= 0); }

static void receive_message(void) {
  struct { long type; char text[4]; } m;
  CHECK(msgrcv(id, &m, 4, 0, 0) == 4 && strcmp(m.text, "abc") == 0);
  CHECK(msgctl(id, IPC_RMID, 0) == 0);
}

static void send_message(void) {
  struct { long type; char text[4]; } m = {1, "abc"};
  CHECK(msgsnd(id, &m, 4, 0) == 0);
}

static void make_semaphore(void) { CHECK((id = semget(IPC_PRIVATE, 1, 0600 | IPC_CREAT)) >= 0); }

static void take_semaphore(void) {
  struct sembuf b = {0, -1, 0};
  CHECK(semop(id, &b, 1) == 0);
  CHECK(semctl(id, 0, IPC_RMID) == 0);
}

static void give_semaphore(void) {
  struct sembuf b = {0, 1, 0};
  CHECK(semop(id, &b, 1) == 0);
}

static void poll_one(void) {
  struct pollfd p = {fds[0], POLLIN, 0}, never = {fds[1], POLLIN, 0};
  double t = now();
  CHECK(poll(&never, 1, 50) == 0);
  CHECK(now() - t > 0.04);
  CHECK(poll(&p, 1, 20000) == 1 && p.revents == POLLIN);
}

static void listen_full(void) {
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  strcpy(a.sun_path, path2);
  CHECK((other = socket(AF_UNIX, SOCK_STREAM, 0)) >= 0);
  CHECK(bind(other, (void*)&a, sizeof a) == 0 && listen(other, 1) == 0);
}

static void accept_one(void) {
  fds[0] = accept(other, 0, 0);
  CHECK(fds[0] >= 0);
}

static void connect_one(void) {
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  strcpy(a.sun_path, path2);
  CHECK((fds[1] = socket(AF_UNIX, SOCK_STREAM, 0)) >= 0);
  CHECK(connect(fds[1], (void*)&a, sizeof a) == 0);
}

/* The changes of a kevent that waits are made once: a second EV_DELETE would fail. */
static void kevent_waits(void) {
  struct kevent ch[2], ev;
  int kq = kqueue();

  CHECK(kq >= 0);
  EV_SET(&ch[0], fds[1], EVFILT_WRITE, EV_ADD | EV_DISABLE, 0, 0, 0);
  CHECK(kevent(kq, ch, 1, 0, 0, 0) == 0);
  EV_SET(&ch[0], fds[1], EVFILT_WRITE, EV_DELETE, 0, 0, 0);
  EV_SET(&ch[1], fds[0], EVFILT_READ, EV_ADD, 0, 0, 0);
  CHECK(kevent(kq, ch, 2, &ev, 1, 0) == 1);
  CHECK(ev.filter == EVFILT_READ && !(ev.flags & EV_ERROR) && ev.data == 1);
  close(kq);
}

static void on_signal(int s) { handled++; }

static void set_handler(int flags) {
  struct sigaction a = {.sa_handler = on_signal, .sa_flags = flags};
  handled = 0;
  CHECK(sigaction(SIGUSR1, &a, 0) == 0);
}

static void with_handler(void) {
  make_pipe();
  set_handler(0);
}

static void with_restart(void) {
  make_pipe();
  set_handler(SA_RESTART);
}

static void read_interrupted(void) {
  CHECK(read(fds[0], in, 1) == -1 && errno == EINTR && handled == 1);
}

static void send_signal(void) { CHECK(pthread_kill(waiter, SIGUSR1) == 0); }

static void signal_and_write(void) {
  send_signal();
  usleep(LATER);
  CHECK(handled == 1);
  write_one();
}

static void suspend(void) {
  sigset_t s;
  sigemptyset(&s);
  CHECK(sigsuspend(&s) == -1 && errno == EINTR && handled == 1);
}

static void block_signal(void) {
  sigset_t s;
  sigemptyset(&s);
  sigaddset(&s, SIGUSR1);
  CHECK(pthread_sigmask(SIG_BLOCK, &s, 0) == 0);
}

static void wait_signal(void) {
  sigset_t s;
  int sig = 0;
  sigemptyset(&s);
  sigaddset(&s, SIGUSR1);
  CHECK(sigwait(&s, &sig) == 0 && sig == SIGUSR1);
}

static void unblock_signal(void) {
  sigset_t s;
  send_signal();
  sigemptyset(&s);
  sigaddset(&s, SIGUSR1);
  CHECK(pthread_sigmask(SIG_UNBLOCK, &s, 0) == 0);
}

static void read_closed(void) { CHECK(recv(fds[0], in, 1, 0) == -1 && errno == EBADF); }

static void close_it(void) {
  CHECK(close(fds[0]) == 0);
  fds[0] = -1;
}

static void* starts_thread(void* arg) { return arg; }

/* The child has only the thread that called fork. It starts threads that wait, too. */
static void* child_writes(void* arg) {
  usleep(1000);
  return (void*)write(((int*)arg)[1], "y", 1);
}

static void forks(void) {
  int st;
  pid_t pid = fork();
  CHECK(pid >= 0);

  if (!pid) {
    int p[2];
    char c = 0;
    pthread_t t;
    alarm(10);

    if (pipe(p) || pthread_create(&t, 0, child_writes, p) || read(p[0], &c, 1) != 1 || c != 'y') {
      _exit(1);
    }

    _exit(9);
  }

  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 9);
  write_one();
}

const struct item cases[] = {
    {"write", make_pipe, write_all, read_all},
    {"send", make_sockets, send_all, read_all},
    {"MSG_WAITALL", make_sockets, receive_all, send_parts},
    {"SO_RCVTIMEO", make_sockets, receive_timeout, write_one},
    {"flock", lock_first, lock_second, unlock_first},
    {"O_EXLOCK", lock_first, open_locked, unlock_first},
    {"F_SETLKW", child_locks, lock_record, sleeps},
    {"wait", child_locks, wait_child, sleeps},
    {"FIFO", make_fifo, open_reader, open_writer},
    {"msgrcv", make_queue, receive_message, send_message},
    {"semop", make_semaphore, take_semaphore, give_semaphore},
    {"poll", make_pipe, poll_one, write_one},
    {"accept", listen_full, accept_one, connect_one},
    {"kevent", make_pipe, kevent_waits, write_one},
    {"EINTR", with_handler, read_interrupted, send_signal},
    {"SA_RESTART", with_restart, read_one, signal_and_write},
    {"sigsuspend", with_handler, suspend, send_signal},
    {"sigwait", block_signal, wait_signal, unblock_signal},
    {"close", make_sockets, read_closed, close_it},
    {"fork", make_pipe, read_one, forks},
};

static void* waits(void* arg) {
  cases[what].waits();
  return arg;
}

int main(void) {
  const char* only = getenv("CASE");

  out = malloc(SIZE);
  in = malloc(SIZE);
  snprintf(path, sizeof path, "/tmp/thread-waits.%d", (int)getpid());
  snprintf(path2, sizeof path2, "/tmp/thread-waits2.%d", (int)getpid());

  for (int i = 0; i < SIZE; i++) {
    out[i] = (char)(i * 7 + (i >> 9));
  }

  for (what = 0; what < (int)(sizeof cases / sizeof *cases); what++) {
    pthread_t t;

    if (only && strcmp(only, cases[what].name)) {
      continue;
    }

    alarm(30); /* ends the program */
    fds[0] = fds[1] = other = -1;
    cases[what].prepare();
    CHECK(pthread_create(&waiter, 0, waits, 0) == 0);
    usleep(LATER);
    CHECK(pthread_create(&t, 0, starts_thread, 0) == 0 && pthread_join(t, 0) == 0);
    cases[what].later();
    CHECK(pthread_join(waiter, 0) == 0);
    close(fds[0]);
    close(fds[1]);
    close(other);
    unlink(path);
    unlink(path2);
  }

  printf("ok\n");
  return 0;
}
