/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The notifications of <notify.h> within one process: notify_post reaches the registrations of this process only, and
   the state of a name lives as long as it has a registration. No name is posted by the system.
   A registration is checked with notify_check, or delivers by signal, by a write to a file descriptor, by a Mach message
   or by a block on a dispatch queue. */
#include <Block.h>
#include <arpa/inet.h>
#include <dispatch/dispatch.h>
#include <errno.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <notify.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* mach_msg is marked unavailable on watchOS; the C library has it there as well. */
extern kern_return_t mrun_c_mach_msg(mach_msg_header_t*, mach_msg_option_t, mach_msg_size_t, mach_msg_size_t,
                                     mach_port_name_t, mach_msg_timeout_t, mach_port_name_t) __asm("_mach_msg");

#ifndef NOTIFY_STATUS_NULL_INPUT /* old SDKs */
#define NOTIFY_STATUS_NULL_INPUT 10
#endif

extern void dispatch_barrier_async(dispatch_queue_t, dispatch_block_t); /* not in the iPhoneOS 4.2 SDK */

typedef void (^handler_t)(int);

enum { BY_CHECK, BY_SIGNAL, BY_FD, BY_PORT, BY_QUEUE };

struct name {
  struct name* next;
  unsigned refs;
  unsigned long long posts;
  uint64_t state;
  char text[];
};

struct reg {
  struct reg* next;
  struct name* name;
  unsigned long long seen; /* posts + 1 at the last notify_check, 0 before the first */
  int token, by, signo, fd, write_fd, suspended, pending;
  mach_port_t port;
  dispatch_queue_t queue;
  handler_t handler;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct name* names;
static struct reg* regs;
static int next_token, atfork_done;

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

/* The child of fork has no registrations (the pipe descriptors stay open). */
static void after_fork(void) {
  static const pthread_mutex_t fresh = PTHREAD_MUTEX_INITIALIZER;

  lock = fresh;
  names = NULL;
  regs = NULL;
}

static struct name* find_name(const char* text) {
  struct name* n = names;

  while (n && strcmp(n->text, text))
    n = n->next;
  return n;
}

static struct reg* find_reg(int token) {
  struct reg* r = regs;

  while (r && r->token != token)
    r = r->next;
  return r;
}

/* With the lock held. */
static void drop_name(struct name* n) {
  if (--n->refs)
    return;

  for (struct name** p = &names; *p; p = &(*p)->next)
    if (*p == n) {
      *p = n->next;
      free(n);
      return;
    }
}

static void deliver(struct reg* r) {
  int token = r->token;

  switch (r->by) {
    case BY_SIGNAL:
      kill(getpid(), r->signo);
      break;
    case BY_FD: {
      uint32_t value = htonl((uint32_t)token);

      write(r->write_fd, &value, sizeof value); /* does not block: a full pipe drops the notification */
      break;
    }
    case BY_PORT: {
      mach_msg_header_t m;

      memset(&m, 0, sizeof m);
      m.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
      m.msgh_size = sizeof m;
      m.msgh_remote_port = r->port;
      m.msgh_id = token;
      mrun_c_mach_msg(&m, MACH_SEND_MSG | MACH_SEND_TIMEOUT, sizeof m, 0, 0, 0, 0);
      break;
    }
    case BY_QUEUE: {
      handler_t handler = r->handler;

      /* Not called when the token is canceled by then. The block keeps the handler. */
      dispatch_async(r->queue, ^{
        sigset_t old;

        enter(&old);
        int live = find_reg(token) != NULL;
        leave(&old);
        if (live)
          handler(token);
      });
      break;
    }
  }
}

uint32_t notify_post(const char* text) {
  sigset_t old;

  if (!text)
    return NOTIFY_STATUS_NULL_INPUT;
  if (!*text)
    return NOTIFY_STATUS_INVALID_NAME;

  enter(&old);
  struct name* n = find_name(text);

  if (n) {
    n->posts++;
    for (struct reg* r = regs; r; r = r->next) {
      if (r->name != n)
        continue;
      if (r->suspended)
        r->pending = 1;
      else
        deliver(r);
    }
  }

  leave(&old);
  return NOTIFY_STATUS_OK;
}

/* With the lock held: adds R, filled but without name and token, for TEXT. */
static uint32_t add(const char* text, int* token, struct reg* r) {
  struct name* n = find_name(text);

  if (!n) {
    if (!(n = calloc(1, sizeof *n + strlen(text) + 1)))
      return NOTIFY_STATUS_FAILED;
    strcpy(n->text, text);
    n->next = names;
    names = n;
  }

  n->refs++;
  r->name = n;
  r->token = next_token++;
  r->next = regs;
  regs = r;
  *token = r->token;

  if (!atfork_done) {
    pthread_atfork(NULL, NULL, after_fork);
    atfork_done = 1;
  }

  return NOTIFY_STATUS_OK;
}

static uint32_t check_input(const char* text, const int* token) {
  if (!text || !token)
    return NOTIFY_STATUS_NULL_INPUT;
  return *text ? NOTIFY_STATUS_OK : NOTIFY_STATUS_INVALID_NAME;
}

static uint32_t simple(const char* text, int* token, int by, int signo) {
  uint32_t status = check_input(text, token);
  struct reg* r;
  sigset_t old;

  if (status)
    return status;
  if (!(r = calloc(1, sizeof *r)))
    return NOTIFY_STATUS_FAILED;
  r->by = by;
  r->signo = signo;
  enter(&old);
  status = add(text, token, r);
  leave(&old);
  if (status)
    free(r);
  return status;
}

uint32_t notify_register_check(const char* text, int* token) {
  return simple(text, token, BY_CHECK, 0);
}

uint32_t notify_register_signal(const char* text, int signo, int* token) {
  if (signo <= 0 || signo >= NSIG)
    return NOTIFY_STATUS_INVALID_SIGNAL;
  return simple(text, token, BY_SIGNAL, signo);
}

uint32_t notify_register_file_descriptor(const char* text, int* fd, int flags, int* token) {
  uint32_t status = check_input(text, token);
  struct reg* r;
  sigset_t old;
  int fds[2];

  if (status)
    return status;
  if (!fd)
    return NOTIFY_STATUS_NULL_INPUT;
  if (!(r = calloc(1, sizeof *r)))
    return NOTIFY_STATUS_FAILED;
  r->by = BY_FD;
  enter(&old);

  if (flags & NOTIFY_REUSE) {
    struct reg* o = regs;

    while (o && !(o->by == BY_FD && o->fd == *fd))
      o = o->next;
    if (o) {
      r->fd = o->fd;
      r->write_fd = o->write_fd;
      status = add(text, token, r);
    } else {
      status = NOTIFY_STATUS_INVALID_FILE;
    }
  } else if (pipe(fds)) {
    status = NOTIFY_STATUS_FAILED;
  } else {
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFL, O_NONBLOCK);
    r->fd = fds[0];
    r->write_fd = fds[1];
    status = add(text, token, r);
    if (status) {
      close(fds[0]);
      close(fds[1]);
    } else {
      *fd = fds[0];
    }
  }

  leave(&old);
  if (status)
    free(r);
  return status;
}

uint32_t notify_register_mach_port(const char* text, mach_port_t* port, int flags, int* token) {
  uint32_t status = check_input(text, token);
  struct reg* r;
  sigset_t old;

  if (status)
    return status;
  if (!port)
    return NOTIFY_STATUS_NULL_INPUT;
  if (!(r = calloc(1, sizeof *r)))
    return NOTIFY_STATUS_FAILED;
  r->by = BY_PORT;
  enter(&old);

  if (flags & NOTIFY_REUSE) {
    struct reg* o = regs;

    while (o && !(o->by == BY_PORT && o->port == *port))
      o = o->next;
    r->port = *port;
    status = o ? add(text, token, r) : NOTIFY_STATUS_INVALID_PORT;
  } else if (mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &r->port) ||
             mach_port_insert_right(mach_task_self(), r->port, r->port, MACH_MSG_TYPE_MAKE_SEND)) {
    status = NOTIFY_STATUS_FAILED;
  } else {
    status = add(text, token, r);
    if (!status)
      *port = r->port;
  }

  leave(&old);
  if (status)
    free(r);
  return status;
}

uint32_t notify_register_dispatch(const char* text, int* token, dispatch_queue_t queue, handler_t handler) {
  uint32_t status = check_input(text, token);
  struct reg* r;
  sigset_t old;

  if (status)
    return status;
  if (!queue || !handler)
    return NOTIFY_STATUS_NULL_INPUT;
  if (!(r = calloc(1, sizeof *r)))
    return NOTIFY_STATUS_FAILED;
  r->by = BY_QUEUE;
  r->queue = queue;
  dispatch_retain(queue);
  r->handler = Block_copy(handler);
  enter(&old);
  status = add(text, token, r);
  leave(&old);

  if (status) {
    Block_release(r->handler);
    dispatch_release(queue);
    free(r);
  }

  return status;
}

uint32_t notify_cancel(int token) {
  struct reg *r, **p;
  sigset_t old;
  int shared = 0;

  enter(&old);

  for (p = &regs; *p && (*p)->token != token; p = &(*p)->next) {
  }

  r = *p;

  if (!r) {
    leave(&old);
    return NOTIFY_STATUS_INVALID_TOKEN;
  }

  *p = r->next;
  drop_name(r->name);

  /* A descriptor or port that other tokens use stays. */
  for (struct reg* o = regs; o; o = o->next)
    if (o->by == r->by && (r->by == BY_FD ? o->fd == r->fd : o->port == r->port))
      shared = 1;

  leave(&old);

  if (r->by == BY_FD && !shared) {
    close(r->fd);
    close(r->write_fd);
  } else if (r->by == BY_PORT && !shared) {
    mach_port_mod_refs(mach_task_self(), r->port, MACH_PORT_RIGHT_RECEIVE, -1);
    mach_port_deallocate(mach_task_self(), r->port);
  } else if (r->by == BY_QUEUE) {
    /* After the blocks that are queued already, which call the handler. */
    handler_t handler = r->handler;

    dispatch_barrier_async(r->queue, ^{
      Block_release(handler);
    });
    dispatch_release(r->queue);
  }

  free(r);
  return NOTIFY_STATUS_OK;
}

/* The calls that act on the registration of a token. */
enum { DO_CHECK, DO_SUSPEND, DO_RESUME, DO_SET, DO_GET, DO_VALID };

static uint32_t with_token(int token, int what, uint64_t* value) {
  uint32_t status = NOTIFY_STATUS_OK;
  sigset_t old;

  enter(&old);
  struct reg* r = find_reg(token);

  if (!r) {
    status = NOTIFY_STATUS_INVALID_TOKEN;
  } else {
    switch (what) {
      case DO_CHECK:
        *value = r->seen != r->name->posts + 1;
        r->seen = r->name->posts + 1;
        break;
      case DO_SUSPEND:
        r->suspended++;
        break;
      case DO_RESUME:
        if (r->suspended && !--r->suspended && r->pending) {
          r->pending = 0;
          deliver(r);
        }
        break;
      case DO_SET:
        r->name->state = *value;
        break;
      case DO_GET:
        *value = r->name->state;
        break;
    }
  }

  leave(&old);
  return status;
}

uint32_t notify_check(int token, int* check) {
  uint64_t value = 0;
  uint32_t status;

  if (!check)
    return NOTIFY_STATUS_NULL_INPUT;
  status = with_token(token, DO_CHECK, &value);
  if (!status)
    *check = (int)value;
  return status;
}

uint32_t notify_suspend(int token) {
  return with_token(token, DO_SUSPEND, NULL);
}

uint32_t notify_resume(int token) {
  return with_token(token, DO_RESUME, NULL);
}

uint32_t notify_set_state(int token, uint64_t state) {
  return with_token(token, DO_SET, &state);
}

uint32_t notify_get_state(int token, uint64_t* state) {
  return state ? with_token(token, DO_GET, state) : NOTIFY_STATUS_NULL_INPUT;
}

_Bool notify_is_valid_token(int token) {
  return with_token(token, DO_VALID, NULL) == NOTIFY_STATUS_OK;
}
