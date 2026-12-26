/* A signal that one thread takes does not cut the transfers of another thread short, which blocks all signals: write,
   writev, send, sendmsg and a receive with MSG_WAITALL transfer everything. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <unistd.h>

#define CHECK(c)                                                                                   \
  do {                                                                                             \
    if (!(c)) {                                                                                    \
      fprintf(stderr, "short-transfer: line %d failed, errno %d, case %d\n", __LINE__, errno, what); \
      exit(1);                                                                                     \
    }                                                                                              \
  } while (0)

enum { SIZE = 4 << 20, CASES = 5 };

static int what, fds[2];
static char* out;
static char* in;

static void handler(int s) {}

static void block_all(void) {
  sigset_t all;
  sigfillset(&all);
  pthread_sigmask(SIG_BLOCK, &all, 0);
}

static void* writer(void* arg) {
  struct iovec v[2] = {{out, SIZE / 2}, {out + SIZE / 2, SIZE / 2}};
  struct msghdr m;
  ssize_t n = 0;

  block_all();
  memset(&m, 0, sizeof m);
  m.msg_iov = v;
  m.msg_iovlen = 2;

  switch (what) {
    case 0: n = write(fds[1], out, SIZE); break;
    case 1: n = writev(fds[1], v, 2); break;
    case 2: n = send(fds[1], out, SIZE, 0); break;
    case 3: n = sendmsg(fds[1], &m, 0); break;
    default:
      for (size_t at = 0; at < SIZE; at += 65536) {
        CHECK(write(fds[1], out + at, 65536) == 65536);
        usleep(1000);
      }
      n = SIZE;
  }

  CHECK(n == SIZE);
  return 0;
}

static void* reader(void* arg) {
  size_t at = 0;

  block_all();

  if (what == 4) {
    CHECK(recv(fds[0], in, SIZE, MSG_WAITALL) == SIZE);
    return 0;
  }

  while (at < SIZE) {
    ssize_t n = read(fds[0], in + at, SIZE - at < 65536 ? SIZE - at : 65536);
    CHECK(n > 0);
    at += (size_t)n;
    usleep(1000);
  }

  return 0;
}

int main(void) {
  struct sigaction sa;
  struct itimerval every = {{0, 3000}, {0, 3000}}, off = {{0, 0}, {0, 0}};

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = handler;
  sa.sa_flags = SA_RESTART;
  sigaction(SIGALRM, &sa, 0);
  out = malloc(SIZE);
  in = malloc(SIZE);

  for (int i = 0; i < SIZE; i++)
    out[i] = (char)(i * 7 + i / 65536);

  for (what = 0; what < CASES; what++) {
    pthread_t w, r;

    CHECK(what < 2 ? pipe(fds) == 0 : socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    memset(in, 0, SIZE);
    CHECK(pthread_create(&r, 0, reader, 0) == 0);
    CHECK(pthread_create(&w, 0, writer, 0) == 0);
    setitimer(ITIMER_REAL, &every, 0);
    pthread_join(w, 0);
    pthread_join(r, 0);
    setitimer(ITIMER_REAL, &off, 0);
    CHECK(!memcmp(in, out, SIZE));
    close(fds[0]);
    close(fds[1]);
  }

  puts("ok");
  return 0;
}
