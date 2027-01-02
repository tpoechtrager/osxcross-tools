/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* POSIX asynchronous I/O (<aio.h>): aio_read, aio_write, aio_fsync, lio_listio and the calls that ask for their state,
   carried out by a few threads of the program with pread, pwrite and fsync. As on Darwin, only what has a position
   works: a pipe or a socket is refused. A refused request fails with EAGAIN. The writes and fsync of a descriptor keep the order of their
   calls. A completion is notified by SIGEV_SIGNAL only, without sigev_value (the loader has no sigqueue). */
#include <aio.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <unistd.h>

#ifndef AIO_CANCEL_ALL_NP
#define AIO_CANCEL_ALL_NP ((int)0x80414c4c)
#endif
#ifndef O_DSYNC
#define O_DSYNC 0x400000
#endif

extern int mrun_worker_create(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*); /* pthread-stubs.c */
extern ssize_t preadv(int, const struct iovec*, int, off_t);
extern ssize_t pwritev(int, const struct iovec*, int, off_t);

enum { OP_READ, OP_WRITE, OP_READV, OP_WRITEV, OP_SYNC };
enum { FREE, QUEUED, RUNNING, DONE };

#define MAX_WORKERS 4
#define MAX_REQUESTS 1024
#define IDLE_MS 100 /* a worker without work ends, so that it does not keep the process alive */

/* A lio_listio with LIO_NOWAIT: its signal when the last of its requests is done. */
struct group {
  unsigned left;
  int signo;
};

struct request {
  struct request* next;
  const struct aiocb* cb;
  struct group* group;
  unsigned long long order;
  void* buffer;
  size_t size;
  off_t offset;
  ssize_t result;
  int state, op, fd, error, signo;
};

struct waiter {
  struct waiter* next;
  int fds[2];
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t work = PTHREAD_COND_INITIALIZER;
static struct request* requests; /* never freed, the free ones are used again */
static struct waiter* waiters;
static unsigned long long submitted;
static unsigned nrequests, nworkers, nidle, atfork_done;

/* A signal handler may call aio_error, aio_return and aio_suspend: no signal while the lock is held. */
static void enter(sigset_t* old) {
  sigset_t all;

  sigfillset(&all);
  pthread_sigmask(SIG_BLOCK, &all, old);
  pthread_mutex_lock(&lock);
}

static void leave(const sigset_t* old) {
  pthread_mutex_unlock(&lock);
  pthread_sigmask(SIG_SETMASK, old, NULL);
}

static void complete(struct request* r, ssize_t result, int error) {
  r->result = result;
  r->error = error;
  r->state = DONE;

  for (struct waiter* w = waiters; w; w = w->next)
    write(w->fds[1], "", 1); /* the pipe does not block: a full one wakes its reader anyway */

  if (r->signo)
    kill(getpid(), r->signo);

  if (r->group && !--r->group->left) {
    if (r->group->signo)
      kill(getpid(), r->group->signo);
    free(r->group);
  }

  r->group = NULL;
}

/* A write or fsync waits for the writes on its descriptor that were asked before it. */
static int ready(const struct request* r) {
  if (r->op == OP_READ || r->op == OP_READV)
    return 1;

  for (const struct request* o = requests; o; o = o->next)
    if (o->fd == r->fd && o->order < r->order && (o->state == QUEUED || o->state == RUNNING) && o->op != OP_READ &&
        o->op != OP_READV)
      return 0;

  return 1;
}

static struct request* next_request(void) {
  struct request* best = NULL;

  for (struct request* r = requests; r; r = r->next)
    if (r->state == QUEUED && (!best || r->order < best->order) && ready(r))
      best = r;

  return best;
}

static void* worker(void* unused) {
  (void)unused;
  pthread_mutex_lock(&lock); /* all signals are blocked in a worker */

  for (;;) {
    struct request* r = next_request();

    if (!r) {
      struct timeval now;
      struct timespec until;

      gettimeofday(&now, NULL);
      until.tv_sec = now.tv_sec + (now.tv_usec / 1000 + IDLE_MS) / 1000;
      until.tv_nsec = (now.tv_usec / 1000 + IDLE_MS) % 1000 * 1000000L;
      nidle++;
      int e = pthread_cond_timedwait(&work, &lock, &until);
      nidle--;
      if (e == ETIMEDOUT && !next_request())
        break;
      continue;
    }

    r->state = RUNNING;
    pthread_mutex_unlock(&lock);

    ssize_t n;

    switch (r->op) {
      case OP_READ: n = pread(r->fd, r->buffer, r->size, r->offset); break;
      case OP_WRITE: n = pwrite(r->fd, r->buffer, r->size, r->offset); break;
      case OP_READV: n = preadv(r->fd, r->buffer, (int)r->size, r->offset); break;
      case OP_WRITEV: n = pwritev(r->fd, r->buffer, (int)r->size, r->offset); break;
      default: n = fsync(r->fd); break;
    }

    int error = n < 0 ? errno : 0;

    if (error)
      n = 0; /* aio_return gives what was transferred, as on macOS */

    pthread_mutex_lock(&lock);
    complete(r, n, error);
    pthread_cond_broadcast(&work); /* a write that waited for this one */
  }

  nworkers--;
  pthread_mutex_unlock(&lock);
  return NULL;
}

/* The child of fork has no requests and no workers. */
static void after_fork(void) {
  static const pthread_mutex_t fresh_lock = PTHREAD_MUTEX_INITIALIZER;
  static const pthread_cond_t fresh_cond = PTHREAD_COND_INITIALIZER;

  lock = fresh_lock;
  work = fresh_cond;
  nworkers = nidle = 0;
  waiters = NULL;

  for (struct request* r = requests; r; r = r->next) {
    r->state = FREE;
    r->group = NULL;
  }
}

/* With the lock held (and all signals blocked, which a new worker inherits). 0 or an errno. */
static int start_worker(void) {
  pthread_attr_t attr;
  pthread_t thread;
  int e;

  if (!atfork_done) {
    pthread_atfork(NULL, NULL, after_fork);
    atfork_done = 1;
  }

  pthread_attr_init(&attr);
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
  e = mrun_worker_create(&thread, &attr, worker, NULL);
  pthread_attr_destroy(&attr);
  if (!e)
    nworkers++;
  return e;
}

static struct request* find(const struct aiocb* cb) {
  for (struct request* r = requests; r; r = r->next)
    if (r->state != FREE && r->cb == cb)
      return r;

  return NULL;
}

static int signal_of(const struct sigevent* e, int* signo) {
  *signo = 0;
  if (!e || e->sigev_notify == SIGEV_NONE)
    return 0;
  if (e->sigev_notify != SIGEV_SIGNAL || e->sigev_signo <= 0 || e->sigev_signo >= NSIG)
    return EINVAL;
  *signo = e->sigev_signo;
  return 0;
}

/* The errno of a request that cannot be queued, 0 if it can. */
static int check(const struct aiocb* cb, int op) {
  struct stat st;
  int flags = fcntl(cb->aio_fildes, F_GETFL), signo;

  if (flags < 0)
    return EBADF;
  if ((op == OP_READ || op == OP_READV) && (flags & O_ACCMODE) == O_WRONLY)
    return EBADF;
  if ((op == OP_WRITE || op == OP_WRITEV) && (flags & O_ACCMODE) == O_RDONLY)
    return EBADF;
  if (op != OP_SYNC && (cb->aio_offset < 0 || cb->aio_nbytes > INT_MAX))
    return EINVAL;
  if (fstat(cb->aio_fildes, &st))
    return EBADF;
  if (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode))
    return ESPIPE;
  return signal_of(&cb->aio_sigevent, &signo);
}

/* With the lock held: a request for CB, NULL with *E set when there is none. A request of CB that is done and was not
   taken with aio_return is dropped. */
static struct request* new_request(const struct aiocb* cb, int* e) {
  struct request *r = find(cb), *free_one = NULL;

  if (r) {
    if (r->state != DONE) {
      *e = EINVAL;
      return NULL;
    }

    r->state = FREE;
  }

  for (r = requests; r; r = r->next)
    if (r->state == FREE) {
      free_one = r;
      break;
    }

  if (!free_one) {
    if (nrequests == MAX_REQUESTS || !(free_one = calloc(1, sizeof *free_one))) {
      *e = EAGAIN;
      return NULL;
    }

    nrequests++;
    free_one->next = requests;
    requests = free_one;
  }

  free_one->cb = cb;
  free_one->group = NULL;
  free_one->order = ++submitted;
  free_one->buffer = (void*)cb->aio_buf;
  free_one->size = cb->aio_nbytes;
  free_one->offset = cb->aio_offset;
  free_one->fd = cb->aio_fildes;
  signal_of(&cb->aio_sigevent, &free_one->signo);
  return free_one;
}

/* With the lock held: queues the request of CB; 0 or an errno. */
static int submit(const struct aiocb* cb, int op, struct group* group) {
  int e = check(cb, op);

  if (e)
    return e;

  struct request* r = new_request(cb, &e);

  if (!r)
    return e;

  r->op = op;
  r->state = QUEUED;

  if (nidle == 0 && nworkers < MAX_WORKERS && start_worker() && !nworkers) {
    r->state = FREE;
    return EAGAIN;
  }

  if (group) {
    r->group = group;
    group->left++;
  }

  pthread_cond_signal(&work);
  return 0;
}

static int single(struct aiocb* cb, int op) {
  sigset_t old;

  enter(&old);
  int e = submit(cb, op, NULL);
  leave(&old);

  if (e) {
    errno = EAGAIN; /* macOS refuses every request like this: a pipe, a bad descriptor, a bad argument */
    return -1;
  }

  return 0;
}

int aio_read(struct aiocb* cb) {
  return single(cb, OP_READ);
}

int aio_write(struct aiocb* cb) {
  return single(cb, OP_WRITE);
}

/* aio_buf and aio_nbytes hold the iovec array and its length (aio_iov and aio_iovcnt of newer SDKs). */
int aio_readv(struct aiocb* cb) {
  return single(cb, OP_READV);
}

int aio_writev(struct aiocb* cb) {
  return single(cb, OP_WRITEV);
}

int aio_fsync(int op, struct aiocb* cb) {
  if (op != O_SYNC && op != O_DSYNC) {
    errno = EINVAL;
    return -1;
  }

  return single(cb, OP_SYNC);
}

int aio_error(const struct aiocb* cb) {
  sigset_t old;

  enter(&old);
  struct request* r = find(cb);
  int result = !r ? -1 : r->state == DONE ? r->error : EINPROGRESS;
  leave(&old);

  if (!r)
    errno = EINVAL;
  return result;
}

ssize_t aio_return(struct aiocb* cb) {
  sigset_t old;
  ssize_t result = -1;
  int error = EINVAL;

  enter(&old);
  struct request* r = find(cb);

  if (r && r->state == DONE) {
    result = r->result;
    error = r->error;
    r->state = FREE;
  }

  leave(&old);
  if (result < 0)
    errno = error;
  return result;
}

int aio_cancel(int fd, struct aiocb* cb) {
  sigset_t old;
  int canceled = 0, running = 0;

  if (fd != AIO_CANCEL_ALL_NP && (fcntl(fd, F_GETFD) < 0 || (cb && cb->aio_fildes != fd))) {
    errno = EBADF;
    return -1;
  }

  enter(&old);

  for (struct request* r = requests; r; r = r->next) {
    if ((fd != AIO_CANCEL_ALL_NP && r->fd != fd) || (cb && r->cb != cb))
      continue;
    if (r->state == QUEUED) {
      complete(r, -1, ECANCELED);
      canceled = 1;
    } else if (r->state == RUNNING) {
      running = 1;
    }
  }

  leave(&old);
  return running ? AIO_NOTCANCELED : canceled ? AIO_CANCELED : AIO_ALLDONE;
}

static void drop_waiter(void* arg) {
  struct waiter* w = arg;
  sigset_t old;

  enter(&old);
  for (struct waiter** p = &waiters; *p; p = &(*p)->next)
    if (*p == w) {
      *p = w->next;
      break;
    }
  leave(&old);
  close(w->fds[0]);
  close(w->fds[1]);
}

/* Whether one (ALL: each) of the listed requests is no longer in progress; NULL entries do not count. */
static int finished(const struct aiocb* const list[], int n, int all) {
  sigset_t old;
  int some = 0, pending = 0;

  enter(&old);
  for (int i = 0; i < n; i++) {
    if (!list[i])
      continue;
    struct request* r = find(list[i]);
    if (r && r->state != DONE)
      pending++;
    else
      some++;
  }
  leave(&old);
  return all ? !pending : some > 0;
}

/* Waits as finished says, at most TIMEOUT. 0, or an errno: EAGAIN after the timeout, EINTR after a signal. The wait is
   a poll of a pipe that every completion writes to, so that it ends with a signal and is a cancellation point. */
static int await(const struct aiocb* const list[], int n, int all, const struct timespec* timeout) {
  struct waiter w;
  struct timeval start, now;
  long long limit = -1;
  sigset_t old;
  int result = 0;

  if (finished(list, n, all))
    return 0;

  if (timeout) {
    limit = (long long)timeout->tv_sec * 1000 + (timeout->tv_nsec + 999999) / 1000000;
    gettimeofday(&start, NULL);
  }

  if (pipe(w.fds))
    return EAGAIN;
  fcntl(w.fds[0], F_SETFL, O_NONBLOCK);
  fcntl(w.fds[1], F_SETFL, O_NONBLOCK);
  enter(&old);
  w.next = waiters;
  waiters = &w;
  leave(&old);

  pthread_cleanup_push(drop_waiter, &w);

  while (!finished(list, n, all)) {
    struct pollfd p = {w.fds[0], POLLIN, 0};
    long long left = -1;
    char bytes[64];

    if (limit >= 0) {
      gettimeofday(&now, NULL);
      left = limit - ((now.tv_sec - start.tv_sec) * 1000LL + (now.tv_usec - start.tv_usec) / 1000);
      if (left <= 0) {
        result = EAGAIN;
        break;
      }
    }

    if (poll(&p, 1, left > INT_MAX ? INT_MAX : (int)left) < 0) {
      result = errno;
      break;
    }

    while (read(w.fds[0], bytes, sizeof bytes) > 0) {
    }
  }

  pthread_cleanup_pop(1);
  return result;
}

int aio_suspend(const struct aiocb* const list[], int n, const struct timespec* timeout) {
  int e = n <= 0 || n > AIO_LISTIO_MAX ? EINVAL : await(list, n, 0, timeout);

  if (e) {
    errno = e;
    return -1;
  }

  return 0;
}

int lio_listio(int mode, struct aiocb* const list[], int n, struct sigevent* event) {
  struct group* group = NULL;
  sigset_t old;
  int signo = 0, failed = 0;

  if ((mode != LIO_WAIT && mode != LIO_NOWAIT) || n < 0 || n > AIO_LISTIO_MAX ||
      (mode == LIO_NOWAIT && signal_of(event, &signo))) {
    errno = EINVAL;
    return -1;
  }

  if (signo) {
    if (!(group = calloc(1, sizeof *group))) {
      errno = EAGAIN;
      return -1;
    }
    group->signo = signo;
    group->left = 1; /* this call, so that it is not done before all are queued */
  }

  enter(&old);

  for (int i = 0; i < n; i++) {
    struct aiocb* cb = list[i];
    int op;

    if (!cb || cb->aio_lio_opcode == LIO_NOP)
      continue;

    switch (cb->aio_lio_opcode) {
      case LIO_READ: op = OP_READ; break;
      case LIO_WRITE: op = OP_WRITE; break;
      case 3: op = OP_READV; break;  /* LIO_READV */
      case 4: op = OP_WRITEV; break; /* LIO_WRITEV */
      default: op = -1; break;
    }

    int e = op < 0 ? EINVAL : submit(cb, op, group);

    if (e) { /* aio_error and aio_return report it */
      int ignored;
      struct request* r = new_request(cb, &ignored);

      if (r) {
        r->op = OP_READ;
        r->signo = 0;
        complete(r, -1, e);
      }

      failed = 1;
    }
  }

  if (group && !--group->left) {
    kill(getpid(), group->signo);
    free(group);
  }

  leave(&old);

  if (mode == LIO_WAIT) {
    int e = await((const struct aiocb* const*)list, n, 1, NULL);

    if (e) {
      errno = e;
      return -1;
    }

    for (int i = 0; i < n; i++)
      if (list[i] && list[i]->aio_lio_opcode != LIO_NOP && aio_error(list[i]) > 0)
        failed = 1;
  }

  if (failed) {
    errno = EIO;
    return -1;
  }

  return 0;
}
