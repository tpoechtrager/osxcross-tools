/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Mach IPC of one task: port names and rights (receive, send, send-once, dead names, port sets), mach_msg with
   simple and complex messages (port rights, out-of-line memory and port arrays), queue limits and timeouts, the
   notifications send-once, no-senders and dead-name, MIG reply ports and a bootstrap name service.

   The kernel side lives here, in the C library: one table maps the names of the task to entries, an entry holds the
   rights of one name, and a port is a message queue. A message in a queue is kept in a form that does not depend on
   the layout of the descriptors (struct kmsg), with the rights it carries. All of it is protected by one lock.
   Waiting threads sleep in mrun_fwait_sig on the sequence word of the port or the port set. The Mach port sources of
   libdispatch use the same queues: see mrun_mach_poll.

   Other processes of the same run (children and their children, see mrun_mach_session) are reached through a
   datagram socket per process in a directory of the run. A port that another process can send to is known
   there as a process id and a number (ident_pid, gid); a right to a port of another process is a proxy port with
   that identity. When a receive right moves to another process, the port keeps its identity: the old process
   forwards what arrives for it, and the new one takes the proxy (or a new port) as the local port. The bootstrap
   name service keeps a file per name in the same directory. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

typedef unsigned int name_t;
typedef int kern_t;
#if defined(__i386__) || defined(__x86_64__)
typedef unsigned long long context_t; /* mach_port_context_t: 64 bits on i386 too, as wide as a pointer elsewhere */
#else
typedef unsigned long context_t;
#endif

extern int mrun_fwait_sig(volatile void* addr, unsigned val, unsigned long us); /* a signal ends the wait */
extern int mrun_fwake(volatile void* addr, long n);
extern unsigned long mrun_wait_us(unsigned long long ns);
extern unsigned long long mach_absolute_time(void);
extern int mach_timebase_info(unsigned* info); /* numerator and denominator */
extern int mrun_clock_ns(int id, unsigned long long* ns);
/* the directory of the run, see syscalls/system/mach-session.cpp */
extern long mrun_mach_session(char* buf, unsigned long size);
extern name_t mach_task_self_;
extern void (*volatile mrun_mach_thread_exit)(void); /* called by pthread_exit */
extern int vm_allocate(name_t task, unsigned long* addr, unsigned long size, int flags);
extern int vm_deallocate(name_t task, unsigned long addr, unsigned long size);

#define KERN_SUCCESS 0
#define KERN_INVALID_ADDRESS 1
#define KERN_INVALID_ARGUMENT 4
#define KERN_FAILURE 5
#define KERN_RESOURCE_SHORTAGE 6
#define KERN_ALREADY_IN_SET 11
#define KERN_NOT_IN_SET 12
#define KERN_NAME_EXISTS 13
#define KERN_INVALID_NAME 15
#define KERN_INVALID_TASK 16
#define KERN_INVALID_RIGHT 17
#define KERN_INVALID_VALUE 18
#define KERN_UREFS_OVERFLOW 19
#define KERN_INVALID_CAPABILITY 20
#define KERN_RIGHT_EXISTS 21

#define MACH_SEND_INVALID_DATA 0x10000002
#define MACH_SEND_INVALID_DEST 0x10000003
#define MACH_SEND_TIMED_OUT 0x10000004
#define MACH_SEND_MSG_TOO_SMALL 0x10000008
#define MACH_SEND_INVALID_REPLY 0x10000009
#define MACH_SEND_INVALID_RIGHT 0x1000000a
#define MACH_SEND_INVALID_MEMORY 0x1000000c
#define MACH_SEND_NO_BUFFER 0x1000000d
#define MACH_SEND_TOO_LARGE 0x1000000e
#define MACH_SEND_INVALID_TYPE 0x1000000f
#define MACH_SEND_INVALID_HEADER 0x10000010
#define MACH_RCV_INVALID_NAME 0x10004002
#define MACH_RCV_TIMED_OUT 0x10004003
#define MACH_RCV_TOO_LARGE 0x10004004
#define MACH_RCV_PORT_CHANGED 0x10004006

#define MACH_SEND_MSG 0x1
#define MACH_RCV_MSG 0x2
#define MACH_RCV_LARGE 0x4
#define MACH_SEND_TIMEOUT 0x10
#define MACH_RCV_TIMEOUT 0x100

#define MACH_PORT_RIGHT_SEND 0
#define MACH_PORT_RIGHT_RECEIVE 1
#define MACH_PORT_RIGHT_SEND_ONCE 2
#define MACH_PORT_RIGHT_PORT_SET 3
#define MACH_PORT_RIGHT_DEAD_NAME 4

#define T_SEND 0x10000u
#define T_RECEIVE 0x20000u
#define T_SEND_ONCE 0x40000u
#define T_PORT_SET 0x80000u
#define T_DEAD_NAME 0x100000u

#define MOVE_RECEIVE 16
#define MOVE_SEND 17
#define MOVE_SEND_ONCE 18
#define COPY_SEND 19
#define MAKE_SEND 20
#define MAKE_SEND_ONCE 21
#define DISPOSE_RECEIVE 24
#define DISPOSE_SEND 25
#define DISPOSE_SEND_ONCE 26

#define BITS_COMPLEX 0x80000000u
#define PORT_DEAD 0xffffffffu

#define DESC_PORT 0
#define DESC_OOL 1
#define DESC_OOL_PORTS 2
#define DESC_OOL_VOLATILE 3

#define QLIMIT_DEFAULT 5
#define QLIMIT_MAX 1024

#define NOTIFY_PORT_DESTROYED 69
#define NOTIFY_NO_SENDERS 70
#define NOTIFY_SEND_ONCE 71
#define NOTIFY_DEAD_NAME 72

#define BOOTSTRAP_NOT_PRIVILEGED 1100
#define BOOTSTRAP_NAME_IN_USE 1101
#define BOOTSTRAP_UNKNOWN_SERVICE 1102
#define BOOTSTRAP_SERVICE_ACTIVE 1103

#define NOTIMEOUT ((unsigned long)-1)

/* No signal handler may run while this file holds its lock: it could leave with longjmp or send a message itself. The
   loader takes signals in read, write and the socket calls, so the calls below use pread, pwrite and the flag
   0x40000000 (GUEST_MSG_LOCKED in src/loader/syscalls/network/messages.cpp). */
#define SOCKET_FLAGS (MSG_DONTWAIT | 0x40000000)

/* The names that the IPC table hands out. Smaller names are those of the other Mach objects of the runtime (the
   task and host ports, thread ports, semaphores): mach_port_deallocate accepts them and does nothing. */
#define FIRST_NAME 0x20000u
#define BOOTSTRAP_NAME 0x1807u

typedef struct {
  unsigned bits, size;
  name_t remote, local, voucher;
  int id;
} header;

struct port;

/* A right in a message: a send right ('S'), a send-once right ('O') or the receive right ('R') of PORT. */
struct right {
  struct port* port;
  char type;
};

struct kdesc {
  unsigned char type, disp, copy, dealloc;
  unsigned count;      /* bytes of out-of-line memory, or ports of an array */
  struct right r;      /* DESC_PORT */
  void* data;          /* DESC_OOL: a copy of the memory */
  struct right* ports; /* DESC_OOL_PORTS */
};

struct kmsg {
  struct kmsg* next;
  struct right dest, reply;
  unsigned other_bits; /* bits other than the dispositions, such as MACH_MSGH_BITS_COMPLEX */
  int id;
  unsigned ndesc, inline_size;
  struct kdesc* desc;
  char* inline_data;
  unsigned long long order;            /* the order of all enqueued messages: a port set returns the oldest */
  unsigned sender[8];                  /* the audit token: auid, euid, egid, ruid, rgid, pid, asid, pidversion */
};

struct pset;

/* Notification requests: a send-once right to the notify port, made when the request was registered. */
struct dnreq {
  struct dnreq* next;
  name_t name;      /* the name of the send right in the space of the requester */
  struct right notify;
};

struct port {
  unsigned refs;    /* names, rights in messages, waiters, the bootstrap table and the export table */
  int ident_pid;    /* other processes know the port as number GID of process IDENT_PID (0: not known there) */
  unsigned gid;
  int dead;
  int has_receive;  /* the receive right exists, in an entry or in a message */
  name_t name;      /* the entry of this task with the receive right or a send right of the port, 0 if none */
  struct kmsg *head, *tail;
  unsigned count, qlimit, seqno, mscount, srights, sorights;
  unsigned moves; /* how often the receive right went into a message: this ends the waits for messages */
  struct pset** sets; /* the port sets that the port is in */
  unsigned nsets, capsets;
  volatile int seq; /* futex word: every enqueue, dequeue and destruction changes it */
  int watched;      /* mrun_mach_poll found no event: the next change wakes the kqueue of libdispatch */
  unsigned long long context;
  int guarded;
  struct right nsrequest;  /* no-senders notification */
  struct right pdrequest;  /* port-destroyed notification (accepted, never sent: receive rights do not move) */
  struct dnreq* dnrequests; /* dead-name notifications of send rights to this port */
  unsigned long long timer_due; /* mk_timer_arm: when a message arrives (mach_absolute_time), 0 if not armed */
  int is_timer;
  int remote_pid; /* a proxy: messages go to this process (the receive right is there, or it forwards them) */
};

struct pset {
  name_t name;
  int dead;
  unsigned refs;
  volatile int seq;
  int watched;
  unsigned n, cap;
  struct port** members;
};

struct entry {
  struct entry* next;
  name_t name;
  unsigned type, urefs; /* urefs of the send right or the dead name */
  unsigned long long id; /* tells a name from an earlier use of the same number */
  struct port* port;
  struct pset* set;
};

/* A thread that waits for its word to change. */
struct waiter {
  struct waiter* next;
  volatile int* word;
  void* thread;
  int kicked;
};

static volatile int lock;
static struct waiter *waiters, *free_waiters;
static struct waiter* poller; /* the one that waits for the socket of this process, for all of them */
static volatile int* watch_word; /* the futex word of the kqueue of libdispatch */
#define NBUCKETS 1024
static struct entry* buckets[NBUCKETS];
static unsigned next_index;
static unsigned long long order_counter, entry_counter;
static unsigned next_gid = 1;

name_t bootstrap_port = BOOTSTRAP_NAME;

static void destroy_port(struct port* p);
static void release_right(struct right r);
static void free_kmsg(struct kmsg* m);
static int remote_send(struct kmsg* m, int timed, unsigned long long deadline);
static void remote_wait(struct waiter* w, int val, unsigned long us);
static int net_active(void);
static void net_forget(void);
static int net_drain(void);
static void forget_port(struct port* p);

/* ---- Locking and the fork child */

/* Called in the child of fork (process.c): the rights of the parent are not inherited. The memory of the old table
   stays allocated, as another thread of the parent may have been changing it when fork copied the process. */
void mrun_mach_after_fork(void) {
  memset(buckets, 0, sizeof buckets);
  next_index = 0;
  lock = 0;
  waiters = free_waiters = poller = 0;
  net_forget();
}

static void forget_names(void); /* the bootstrap registrations and the MIG reply port of the parent */

static void ipc_lock(void) {
  mrun_lock(&lock);
}

static void ipc_unlock(void) {
  mrun_unlock(&lock);
}

/* ---- Names */

static struct entry* find(name_t name) {
  struct entry* e;

  for (e = buckets[name % NBUCKETS]; e; e = e->next)
    if (e->name == name)
      return e;
  return 0;
}

static void port_unref(struct port* p) {
  if (--p->refs == 0) {
    free(p->sets);
    free(p);
  }
}

static void pset_unref(struct pset* s) {
  if (--s->refs == 0) {
    free(s->members);
    free(s);
  }
}

/* A send or send-once right whose port died turns into a dead name, as the kernel reports it. */
static void check_dead(struct entry* e) {
  struct port* p = e->port;

  if (!p || !p->dead || (e->type & T_RECEIVE))
    return;

  if (e->type & T_SEND_ONCE) {
    e->urefs = 1;
    p->sorights--;
  } else if (e->type & T_SEND) {
    p->srights--;
  }

  e->type = T_DEAD_NAME;
  if (p->name == e->name)
    p->name = 0;
  e->port = 0;
  port_unref(p);
}

static struct entry* lookup(name_t name) {
  struct entry* e = find(name);

  if (e)
    check_dead(e);
  return e;
}

static struct entry* new_entry(name_t name) {
  struct entry* e = calloc(1, sizeof *e);

  if (!e)
    return 0;

  if (!name) {
    do
      name = ((FIRST_NAME >> 8) + next_index++) << 8 | 3;
    while (find(name));
  }

  e->name = name;
  e->id = ++entry_counter;
  e->next = buckets[name % NBUCKETS];
  buckets[name % NBUCKETS] = e;
  return e;
}

static void remove_entry(struct entry* e) {
  struct entry** pp = &buckets[e->name % NBUCKETS];

  while (*pp != e)
    pp = &(*pp)->next;
  *pp = e->next;
  free(e);
}

static struct port* new_port(void) {
  struct port* p = calloc(1, sizeof *p);

  if (p)
    p->qlimit = QLIMIT_DEFAULT;
  return p;
}

static void wake_poller(void);

static void wake_word(volatile int* word) {
  __atomic_add_fetch(word, 1, __ATOMIC_SEQ_CST);
  mrun_fwake(word, -1);
  if (poller && poller->word == word)
    wake_poller();
}

static void wake_set(struct pset* s) {
  wake_word(&s->seq);
  if (s->watched) {
    s->watched = 0;
    wake_word(watch_word);
  }
}

static void wake_port(struct port* p) {
  unsigned i;

  wake_word(&p->seq);
  if (p->watched) {
    p->watched = 0;
    wake_word(watch_word);
  }
  for (i = 0; i < p->nsets; i++)
    wake_set(p->sets[i]);
}

/* ---- Notifications */

static void enqueue(struct port* p, struct kmsg* m);

static struct kmsg* alloc_kmsg(unsigned ndesc, unsigned inline_size) {
  struct kmsg* m = calloc(1, sizeof *m + ndesc * sizeof(struct kdesc) + inline_size + 8);

  if (!m)
    return 0;
  m->ndesc = ndesc;
  m->inline_size = inline_size;
  m->desc = (struct kdesc*)(m + 1);
  m->inline_data = (char*)(m->desc + ndesc);
  return m;
}

static void set_sender(struct kmsg* m) {
  m->sender[0] = getuid();
  m->sender[1] = geteuid();
  m->sender[2] = getegid();
  m->sender[3] = getuid();
  m->sender[4] = getgid();
  m->sender[5] = (unsigned)getpid();
}

/* Sends a kernel notification with BODY (INLINE_SIZE bytes after the header, with the NDR record) over the
   send-once right R. */
static void notify(struct right r, int id, const void* body, unsigned inline_size) {
  struct kmsg* m;

  if (!r.port)
    return;
  m = alloc_kmsg(0, inline_size);
  if (!m) {
    release_right(r);
    return;
  }

  m->dest = r;
  m->id = id;
  memcpy(m->inline_data, body, inline_size);
  /* The kernel is the sender: the audit token of the kernel task is zero. */
  if (r.port->remote_pid) {
    if (remote_send(m, 0, 0) != 0)
      free_kmsg(m);
  } else {
    enqueue(r.port, m);
  }
}

static void ndr_body(unsigned char* b, unsigned value) {
  /* NDR_record of the host: little endian, ASCII, IEEE floating point */
  static const unsigned char ndr[8] = {0, 0, 0, 0, 1, 0, 0, 0};

  memcpy(b, ndr, 8);
  memcpy(b + 8, &value, 4);
}

static void send_no_senders(struct port* p) {
  unsigned char b[12];
  struct right r = p->nsrequest;

  if (!r.port || p->srights || p->dead)
    return;
  p->nsrequest.port = 0;
  ndr_body(b, p->mscount);
  notify(r, NOTIFY_NO_SENDERS, b, sizeof b);
}

/* ---- Rights */

static void drop_send(struct port* p) {
  p->srights--;
  if (p->srights == 0)
    send_no_senders(p);
}

static void release_right(struct right r) {
  struct port* p = r.port;

  if (!p)
    return;

  switch (r.type) {
    case 'S':
      if (!p->dead)
        drop_send(p);
      break;
    case 'O':
      if (!p->dead) {
        notify(r, NOTIFY_SEND_ONCE, 0, 0); /* the notification uses up the right */
        return;
      }
      p->sorights--;
      break;
    case 'R':
      destroy_port(p);
      break;
  }

  port_unref(p);
}

static void free_kmsg_rights(struct kmsg* m) {
  unsigned i, j;

  release_right(m->dest);
  release_right(m->reply);
  for (i = 0; i < m->ndesc; i++) {
    struct kdesc* d = &m->desc[i];

    if (d->type == DESC_PORT)
      release_right(d->r);
    else if (d->type == DESC_OOL_PORTS)
      for (j = 0; j < d->count; j++)
        release_right(d->ports[j]);
  }
}

static void free_kmsg(struct kmsg* m) {
  unsigned i;

  for (i = 0; i < m->ndesc; i++) {
    free(m->desc[i].data);
    free(m->desc[i].ports);
  }
  free(m);
}

static int in_set(const struct port* p, const struct pset* s) {
  unsigned i;

  for (i = 0; i < p->nsets; i++)
    if (p->sets[i] == s)
      return 1;
  return 0;
}

static void remove_from_set(struct port* p, struct pset* s) {
  unsigned i;

  for (i = 0; p->sets[i] != s; i++)
    ;
  p->sets[i] = p->sets[--p->nsets];
  for (i = 0; s->members[i] != p; i++)
    ;
  s->members[i] = s->members[--s->n];
  wake_set(s);
}

static void remove_from_sets(struct port* p) {
  while (p->nsets)
    remove_from_set(p, p->sets[p->nsets - 1]);
}

static void destroy_port(struct port* p) {
  struct kmsg* m;
  struct dnreq* d;
  struct entry* e;

  if (p->dead)
    return;

  /* With a port-destroyed request, the receive right goes to the notify port instead, queue and all. */
  if (p->pdrequest.port && !p->remote_pid && (m = alloc_kmsg(1, 0)) != 0) {
    m->dest = p->pdrequest;
    p->pdrequest.port = 0;
    m->id = NOTIFY_PORT_DESTROYED;
    m->other_bits = BITS_COMPLEX;
    m->desc[0].type = DESC_PORT;
    m->desc[0].disp = MOVE_RECEIVE;
    m->desc[0].r.port = p;
    m->desc[0].r.type = 'R';
    p->refs++;
    p->mscount = 0;
    p->moves++;
    remove_from_sets(p);
    wake_port(p);
    if (m->dest.port->remote_pid) {
      remote_send(m, 0, 0); /* takes care of the rights of M */
      free_kmsg(m);
    } else {
      enqueue(m->dest.port, m);
    }
    return;
  }

  p->dead = 1;
  p->has_receive = 0;
  p->timer_due = 0;
  remove_from_sets(p);

  while ((m = p->head) != 0) {
    p->head = m->next;
    p->count--;
    free_kmsg_rights(m);
    free_kmsg(m);
  }

  p->tail = 0;
  if (p->nsrequest.port) {
    release_right(p->nsrequest);
    p->nsrequest.port = 0;
  }
  if (p->pdrequest.port) {
    release_right(p->pdrequest);
    p->pdrequest.port = 0;
  }

  while ((d = p->dnrequests) != 0) {
    unsigned char b[12];

    p->dnrequests = d->next;
    /* the name becomes a dead name now, with one more reference for the notification */
    e = find(d->name);
    if (e && e->port == p && (e->type & (T_SEND | T_SEND_ONCE)) && !(e->type & T_RECEIVE) && p->refs > 1) {
      check_dead(e);
      e->urefs++;
    }
    ndr_body(b, d->name);
    notify(d->notify, NOTIFY_DEAD_NAME, b, sizeof b);
    free(d);
  }

  wake_port(p);
  forget_port(p);
}

/* Checks that NAME holds what DISP takes from it. */
static kern_t check_copyin(name_t name, unsigned disp, kern_t err) {
  struct entry* e = lookup(name);

  if (!e)
    return err;

  switch (disp) {
    case MOVE_RECEIVE:
      return (e->type & T_RECEIVE) ? 0 : err;
    case MOVE_SEND:
    case COPY_SEND:
      return (e->type & T_SEND) ? 0 : err;
    case MAKE_SEND:
    case MAKE_SEND_ONCE:
      return (e->type & T_RECEIVE) ? 0 : err;
    case MOVE_SEND_ONCE:
      return (e->type & T_SEND_ONCE) ? 0 : err;
  }

  return err;
}

/* Takes the right that DISP describes from NAME (check_copyin has accepted it). The right holds a reference. */
static struct right copyin(name_t name, unsigned disp) {
  struct entry* e = lookup(name);
  struct right r = {e->port, 0};

  switch (disp) {
    case MOVE_RECEIVE:
      r.type = 'R';
      e->type &= ~T_RECEIVE;
      r.port->moves++;
      remove_from_sets(r.port);
      wake_port(r.port);
      if (!e->type) {
        r.port->name = 0;
        remove_entry(e);
        return r; /* the reference of the entry goes to the right */
      }
      break;
    case MOVE_SEND:
      r.type = 'S';
      if (--e->urefs > 0) {
        r.port->srights++;
      } else {
        e->type &= ~T_SEND;
        if (!e->type) {
          r.port->name = 0;
          remove_entry(e);
          return r;
        }
      }
      break;
    case COPY_SEND:
      r.type = 'S';
      r.port->srights++;
      break;
    case MAKE_SEND:
      r.type = 'S';
      r.port->srights++;
      r.port->mscount++;
      break;
    case MAKE_SEND_ONCE:
      r.type = 'O';
      r.port->sorights++;
      break;
    case MOVE_SEND_ONCE:
      r.type = 'O';
      remove_entry(e);
      return r;
  }

  r.port->refs++;
  return r;
}

/* Puts right R into the name space and returns its name. MACH_PORT_DEAD for a right to a dead port. */
static name_t copyout(struct right r) {
  struct port* p = r.port;
  struct entry* e;

  if (!p)
    return 0;

  if (p->dead && r.type != 'R') {
    if (r.type == 'S')
      p->srights--;
    else
      p->sorights--;
    port_unref(p);
    return PORT_DEAD;
  }

  if (r.type == 'O') {
    e = new_entry(0);
    e->type = T_SEND_ONCE;
    e->urefs = 1;
    e->port = p;
    return e->name; /* the right's reference goes to the entry */
  }

  e = p->name ? find(p->name) : 0;

  if (e) {
    if (r.type == 'S') {
      if (e->type & T_SEND)
        p->srights--; /* two send rights of one task are one right */
      e->type |= T_SEND;
      e->urefs++;
    } else {
      e->type |= T_RECEIVE;
      p->has_receive = 1;
    }
    port_unref(p);
    return e->name;
  }

  e = new_entry(0);
  e->type = r.type == 'S' ? T_SEND : T_RECEIVE;
  e->urefs = r.type == 'S';
  e->port = p;
  p->name = e->name;
  return e->name;
}

/* ---- Queues */

static void enqueue(struct port* p, struct kmsg* m) {
  m->next = 0;
  m->order = ++order_counter;
  if (p->tail)
    p->tail->next = m;
  else
    p->head = m;
  p->tail = m;
  p->count++;
  wake_port(p);
}

static unsigned long long now_ns(void) {
  unsigned long long t = 0;

  mrun_clock_ns(6, &t);
  return t;
}

/* The microseconds to wait until DEADLINE (monotonic ns), 0 when it has passed; NOTIMEOUT without one. */
static unsigned long wait_us(int timed, unsigned long long deadline) {
  unsigned long long t;

  if (!timed)
    return NOTIMEOUT;
  t = now_ns();
  return t >= deadline ? 0 : mrun_wait_us(deadline - t);
}

/* A signal handler can leave a wait with longjmp or pthread_exit. Its thread then no longer waits, and above all does not
   read the socket. */
static void drop_left_waits(void* thread) {
  struct waiter** pp = &waiters;

  while (*pp) {
    struct waiter* w = *pp;

    if (w->thread != thread) {
      pp = &w->next;
      continue;
    }
    *pp = w->next; /* not freed: with a handler that waits itself, the wait goes on afterwards */
    if (poller == w)
      poller = 0;
  }
}

static void thread_exit(void) {
  if (!__atomic_load_n(&waiters, __ATOMIC_RELAXED))
    return;
  ipc_lock();
  drop_left_waits(pthread_self());
  if (net_active() && !poller && waiters)
    wake_word(waiters->word);
  ipc_unlock();
}

/* Waits until *WORD differs from VAL, at most US microseconds. Called with the lock held; returns with it held. */
static void wait_word(volatile int* word, int val, unsigned long us) {
  struct waiter **pp, *w;

  drop_left_waits(pthread_self());
  w = free_waiters;
  /* Not on the stack: a signal handler may leave the wait with longjmp. */
  if (w)
    free_waiters = w->next;
  else if (!(w = malloc(sizeof *w)))
    return;
  mrun_mach_thread_exit = thread_exit;
  w->word = word;
  w->thread = pthread_self();
  w->kicked = 0;
  w->next = waiters;
  waiters = w;

  if (net_active()) {
    remote_wait(w, val, us);
  } else {
    ipc_unlock();
    mrun_fwait_sig(word, (unsigned)val, us);
    ipc_lock();
  }

  for (pp = &waiters; *pp; pp = &(*pp)->next)
    if (*pp == w) {
      *pp = w->next;
      w->next = free_waiters;
      free_waiters = w;
      break;
    }

  /* Somebody must wait for the socket: another thread takes it over if this one had it, or was to take it. */
  if (net_active() && !poller && waiters)
    wake_word(waiters->word);
}

/* ---- Message layout of the program */

#if defined(__LP64__)
#define OOL_SIZE 16
#else
#define OOL_SIZE 12
#endif

static unsigned desc_size(unsigned type) {
  return type == DESC_PORT ? 12 : OOL_SIZE;
}

/* Out-of-line descriptor: address, then size and the flag bytes in the order of the architecture. */
static void get_ool(const unsigned char* d, void** addr, unsigned* size) {
  memcpy(addr, d, sizeof(void*));
#if defined(__LP64__)
  memcpy(size, d + 12, 4);
#else
  memcpy(size, d + 4, 4);
#endif
}

static void put_ool(unsigned char* d, void* addr, unsigned size, unsigned char dealloc, unsigned char copy,
                    unsigned char disp, unsigned char type) {
  memcpy(d, &addr, sizeof(void*));
#if defined(__LP64__)
  d[8] = dealloc;
  d[9] = copy;
  d[10] = disp;
  d[11] = type;
  memcpy(d + 12, &size, 4);
#else
  memcpy(d + 4, &size, 4);
  d[8] = dealloc;
  d[9] = copy;
  d[10] = disp;
  d[11] = type;
#endif
}

static unsigned user_size(const struct kmsg* m) {
  unsigned s = sizeof(header) + m->inline_size, i;

  if (m->other_bits & BITS_COMPLEX) {
    s += 4;
    for (i = 0; i < m->ndesc; i++)
      s += desc_size(m->desc[i].type);
  }
  return s;
}

static int send_disp(unsigned d) {
  return d == MOVE_SEND || d == MOVE_SEND_ONCE || d == COPY_SEND || d == MAKE_SEND || d == MAKE_SEND_ONCE;
}

static int port_disp(unsigned d) {
  return send_disp(d) || d == MOVE_RECEIVE;
}

static unsigned received_disp(char type) {
  return type == 'S' ? MOVE_SEND : type == 'O' ? MOVE_SEND_ONCE : type == 'R' ? MOVE_RECEIVE : 0;
}

/* Takes the right of a descriptor, 0 if NAME does not hold it. An earlier descriptor may have taken it. */
static int take_right(name_t name, unsigned disp, struct right* r) {
  if (!name || name == PORT_DEAD)
    return 1;
  if (!port_disp(disp) || check_copyin(name, disp, 1))
    return 0;
  *r = copyin(name, disp);
  return 1;
}

/* Builds the message to send from the program's MSG and takes its rights. Returns 0 or the error of mach_msg, with
   the lock held. */
static kern_t build_kmsg(const unsigned char* msg, unsigned size, struct kmsg** out) {
  header h;
  unsigned rdisp, ldisp, ndesc = 0, off = sizeof h, i, j;
  struct kmsg* m;
  kern_t r;

  memcpy(&h, msg, sizeof h);
  rdisp = h.bits & 0x1f;
  ldisp = (h.bits >> 8) & 0x1f;

  if (h.bits & BITS_COMPLEX) {
    if (size < off + 4)
      return MACH_SEND_MSG_TOO_SMALL;
    memcpy(&ndesc, msg + off, 4);
    off += 4;
    for (i = 0; i < ndesc; i++) {
      if (off + 12 > size)
        return MACH_SEND_MSG_TOO_SMALL;
      if (msg[off + 11] > DESC_OOL_VOLATILE)
        return MACH_SEND_INVALID_TYPE;
      off += desc_size(msg[off + 11]);
      if (off > size)
        return MACH_SEND_MSG_TOO_SMALL;
    }
  }

  if ((r = check_copyin(h.remote, rdisp, MACH_SEND_INVALID_DEST)) != 0)
    return r;
  if (!ldisp)
    h.local = 0; /* a reply port without a disposition carries no right */
  if (h.local && h.local != PORT_DEAD && (r = check_copyin(h.local, ldisp, MACH_SEND_INVALID_REPLY)) != 0)
    return r;
  if (h.local && h.local == h.remote && rdisp == ldisp &&
      (rdisp == MOVE_SEND_ONCE || (rdisp == MOVE_SEND && lookup(h.remote)->urefs < 2)))
    return MACH_SEND_INVALID_DEST;

  m = alloc_kmsg(ndesc, size - off);
  if (!m)
    return MACH_SEND_NO_BUFFER;

  m->id = h.id;
  m->other_bits = h.bits & ~0x1f1f1fu;
  set_sender(m);
  memcpy(m->inline_data, msg + off, m->inline_size);

  /* The header comes first, as in the kernel: its rights are gone when one of the body is invalid. A copy of the same
     right comes before the move. */
  if (rdisp != MOVE_SEND)
    m->dest = copyin(h.remote, rdisp);
  if (h.local && h.local != PORT_DEAD)
    m->reply = copyin(h.local, ldisp);
  if (rdisp == MOVE_SEND)
    m->dest = copyin(h.remote, rdisp);

  off = sizeof h + ((h.bits & BITS_COMPLEX) ? 4 : 0);
  for (i = 0; i < ndesc; i++) {
    const unsigned char* d = msg + off;
    struct kdesc* k = &m->desc[i];

    k->type = d[11];
    k->disp = d[10];
    if (k->type == DESC_PORT) {
      name_t n;

      memcpy(&n, d, 4);
      if (!take_right(n, d[10], &k->r))
        goto invalid;
    } else if (k->type == DESC_OOL || k->type == DESC_OOL_VOLATILE) {
      void* a;

      get_ool(d, &a, &k->count);
      k->dealloc = d[8];
      k->copy = d[9];
      if (k->count) {
        k->data = malloc(k->count);
        if (k->data)
          memcpy(k->data, a, k->count);
        if (k->dealloc)
          vm_deallocate(mach_task_self_, (unsigned long)a, k->count);
      }
    } else {
      void* a;
      name_t n;
      unsigned cnt;

      get_ool(d, &a, &cnt);
      k->dealloc = d[8];
      k->ports = calloc(cnt ? cnt : 1, sizeof *k->ports);
      if (!k->ports)
        goto invalid;
      for (j = 0; j < cnt; j++) {
        memcpy(&n, (char*)a + 4 * j, 4);
        if (!take_right(n, d[10], &k->ports[j]))
          goto invalid;
        k->count++;
      }
      if (k->dealloc && k->count)
        vm_deallocate(mach_task_self_, (unsigned long)a, 4 * k->count);
    }
    off += desc_size(d[11]);
  }

  *out = m;
  return 0;

invalid:
  free_kmsg_rights(m); /* those that were not taken yet have no port */
  free_kmsg(m);
  return MACH_SEND_INVALID_RIGHT;
}

/* Whether M carries the receive right of its destination: nobody could receive it. */
static int holds_dest(const struct kmsg* m) {
  unsigned i, j;

  for (i = 0; i < m->ndesc; i++) {
    const struct kdesc* k = &m->desc[i];

    if (k->type == DESC_PORT && k->r.type == 'R' && k->r.port == m->dest.port)
      return 1;
    if (k->type == DESC_OOL_PORTS)
      for (j = 0; j < k->count; j++)
        if (k->ports[j].type == 'R' && k->ports[j].port == m->dest.port)
          return 1;
  }
  return 0;
}

static void copyout_body(struct kmsg* m, unsigned char* msg);

/* A message that found no room in time comes back to the sender as if it had received it: the rights and the memory
   that it carries are the ones of the message now, and mach_msg_destroy releases them. */
static void give_back(struct kmsg* m, unsigned char* msg) {
  header h;

  h.bits = m->other_bits | received_disp(m->dest.type) | received_disp(m->reply.type) << 8;
  h.size = user_size(m);
  h.remote = copyout(m->dest);
  h.local = copyout(m->reply);
  h.voucher = 0;
  h.id = m->id;
  memcpy(msg, &h, sizeof h);
  copyout_body(m, msg);
}

static kern_t do_send(void* msg, unsigned option, unsigned size, unsigned timeout) {
  header h;
  struct entry* e;
  struct port* p;
  struct kmsg* m;
  unsigned rdisp, ldisp;
  unsigned long long deadline = 0;
  int timed = (option & MACH_SEND_TIMEOUT) != 0;
  kern_t r;

  if (size < sizeof h || (size & 3))
    return MACH_SEND_MSG_TOO_SMALL;
  memcpy(&h, msg, sizeof h);
  rdisp = h.bits & 0x1f;
  ldisp = (h.bits >> 8) & 0x1f;
  if (!send_disp(rdisp) || (ldisp && !send_disp(ldisp)))
    return MACH_SEND_INVALID_HEADER;
  if (timed)
    deadline = now_ns() + (unsigned long long)timeout * 1000000ull;

  ipc_lock();

  for (;;) {
    e = lookup(h.remote);
    if (!e || check_copyin(h.remote, rdisp, 1)) {
      ipc_unlock();
      return MACH_SEND_INVALID_DEST;
    }

    p = e->port;
    /* A send-once right may always send; others wait while the queue is full. */
    if (p->remote_pid || rdisp == MOVE_SEND_ONCE || rdisp == MAKE_SEND_ONCE || p->count < p->qlimit)
      break;

    {
      unsigned long us = wait_us(timed, deadline);
      int s = p->seq;

      if (us == 0) {
        r = build_kmsg(msg, size, &m);
        if (r == 0) {
          give_back(m, msg);
          free_kmsg(m);
          r = MACH_SEND_TIMED_OUT;
        }
        ipc_unlock();
        return r;
      }
      p->refs++;
      wait_word(&p->seq, s, us);
      port_unref(p);
    }
  }

  r = build_kmsg(msg, size, &m);
  if (r != 0) {
    ipc_unlock();
    return r;
  }

  if (holds_dest(m)) { /* the port dies with the message, as on Darwin */
    free_kmsg_rights(m);
    free_kmsg(m);
    ipc_unlock();
    return 0;
  }

  if (p->remote_pid) {
    r = remote_send(m, timed, deadline);
    if (r == MACH_SEND_TIMED_OUT)
      give_back(m, msg);
    free_kmsg(m);
    ipc_unlock();
    return r;
  }

  enqueue(p, m);
  ipc_unlock();
  return 0;
}

/* Trailer sizes of MACH_RCV_TRAILER_ELEMENTS 0 to 7: null, seqno, sender, audit, ctx, av (twice), labels. */
static unsigned trailer_size(unsigned option) {
  static const unsigned char sizes[8] = {8, 12, 20, 52, 60, 68, 68, 68};
  unsigned el = (option >> 24) & 0xf;

  return el < 8 ? sizes[el] : 76;
}

/* Copies message M out to MSG (the lock is held, M is off the queue). NAME is the receive right's name. */
/* Writes what follows the header of M; the rights in it get names. */
static void copyout_body(struct kmsg* m, unsigned char* msg) {
  unsigned off = sizeof(header), i, j;

  if (m->other_bits & BITS_COMPLEX) {
    memcpy(msg + off, &m->ndesc, 4);
    off += 4;
    for (i = 0; i < m->ndesc; i++) {
      struct kdesc* k = &m->desc[i];
      unsigned char* d = msg + off;

      memset(d, 0, desc_size(k->type));
      if (k->type == DESC_PORT) {
        name_t n = copyout(k->r);

        memcpy(d, &n, 4);
        d[10] = (unsigned char)(k->r.port ? received_disp(k->r.type) : k->disp);
        d[11] = DESC_PORT;
      } else if (k->type == DESC_OOL || k->type == DESC_OOL_VOLATILE) {
        unsigned long a = 0;

        if (k->count && vm_allocate(mach_task_self_, &a, k->count, 1) == 0 && k->data)
          memcpy((void*)a, k->data, k->count);
        put_ool(d, (void*)a, k->count, 1, 1, 0, k->type);
      } else {
        unsigned long a = 0;
        unsigned char disp = (unsigned char)k->disp;

        if (k->count && vm_allocate(mach_task_self_, &a, 4ul * k->count, 1) == 0) {
          for (j = 0; j < k->count; j++) {
            name_t n = copyout(k->ports[j]);

            if (k->ports[j].port)
              disp = (unsigned char)received_disp(k->ports[j].type);
            memcpy((char*)a + 4 * j, &n, 4);
          }
        }
        put_ool(d, (void*)a, k->count, 1, 1, disp, DESC_OOL_PORTS);
      }
      off += desc_size(k->type);
    }
  }

  memcpy(msg + off, m->inline_data, m->inline_size);
}

static void copyout_kmsg(struct kmsg* m, unsigned char* msg, name_t name, unsigned seqno, unsigned option,
                         unsigned long long context) {
  header h;
  unsigned size = user_size(m), ts = trailer_size(option);
  unsigned char t[76];

  h.bits = m->other_bits | received_disp(m->reply.type) | received_disp(m->dest.type) << 8;
  h.size = size;
  h.remote = copyout(m->reply);
  h.local = name;
  h.voucher = 0;
  h.id = m->id;

  /* The destination right goes away with the receive: its count drops. */
  if (m->dest.type == 'S')
    drop_send(m->dest.port);
  else if (m->dest.type == 'O')
    m->dest.port->sorights--;
  port_unref(m->dest.port);

  copyout_body(m, msg);
  memcpy(msg, &h, sizeof h);

  memset(t, 0, sizeof t);
  memcpy(t + 4, &ts, 4);
  memcpy(t + 8, &seqno, 4);
  memcpy(t + 12, &m->sender[1], 4); /* the security token: euid and egid */
  memcpy(t + 16, &m->sender[2], 4);
  memcpy(t + 20, m->sender, 32);
  memcpy(t + 52, &context, 8);
  memcpy(msg + size, t, ts);
}

static void signal_port(struct port* p, unsigned size);

/* The message of a timer port (mk_timer_arm) whose time has come. DUE becomes the earlier one of DUE and the time
   of the timer; 0 stands for no time. */
static void check_timer(struct port* p, unsigned long long* due) {
  if (!p->timer_due)
    return;
  if (p->timer_due > mach_absolute_time()) {
    if (!*due || p->timer_due < *due)
      *due = p->timer_due;
    return;
  }
  p->timer_due = 0;
  if (!p->head)
    signal_port(p, 24); /* mk_timer_expire_msg_t: three unused 64-bit values */
}

/* US microseconds, or less when a timer is due before. */
static unsigned long until_timer(unsigned long us, unsigned long long due) {
  unsigned tb[2];
  unsigned long long now = mach_absolute_time(), ns;
  unsigned long t;

  if (!due)
    return us;
  if (due <= now)
    return 1;
  mach_timebase_info(tb);
  ns = tb[0] == tb[1] ? due - now : (unsigned long long)((double)(due - now) * tb[0] / tb[1]) + 1;
  t = mrun_wait_us(ns);
  return us == NOTIMEOUT || t < us ? t : us;
}

static struct port* oldest_member(struct pset* s, unsigned long long* due) {
  struct port* best = 0;
  unsigned i;

  for (i = 0; i < s->n; i++) {
    struct port* p = s->members[i];

    check_timer(p, due);
    if (p->head && (!best || p->head->order < best->head->order))
      best = p;
  }
  return best;
}

static kern_t do_receive(void* msg, unsigned option, unsigned size, name_t name, unsigned timeout) {
  unsigned long long deadline = 0;
  int timed = (option & MACH_RCV_TIMEOUT) != 0;
  struct entry* e;
  struct port* p = 0;
  struct pset* s = 0;
  unsigned moves = 0;
  kern_t r = 0;

  if (timed)
    deadline = now_ns() + (unsigned long long)timeout * 1000000ull;

  ipc_lock();
  e = lookup(name);
  if (!e || !(e->type & (T_RECEIVE | T_PORT_SET))) {
    ipc_unlock();
    return MACH_RCV_INVALID_NAME;
  }

  if (e->type & T_RECEIVE) {
    p = e->port;
    p->refs++;
    moves = p->moves;
  } else {
    s = e->set;
    s->refs++;
  }

  for (;;) {
    struct port* from = p;
    struct kmsg* m;
    unsigned need;
    unsigned long long due = 0;

    if (net_active())
      net_drain();
    if ((p && (p->dead || p->moves != moves)) || (s && s->dead)) {
      r = MACH_RCV_PORT_CHANGED;
      break;
    }

    if (s)
      from = oldest_member(s, &due);
    else
      check_timer(p, &due);

    if (from && from->head) {
      m = from->head;
      need = user_size(m) + trailer_size(option);

      if (need > size) {
        header h;

        if (option & MACH_RCV_LARGE) {
          h.size = user_size(m);
          memcpy((char*)msg + offsetof(header, size), &h.size, 4);
          r = MACH_RCV_TOO_LARGE;
          break;
        }

        from->head = m->next;
        if (!from->head)
          from->tail = 0;
        from->count--;
        from->seqno++;
        wake_port(from);
        memset(&h, 0, sizeof h);
        h.size = sizeof h;
        h.local = from->name;
        h.id = m->id;
        memcpy(msg, &h, sizeof h);
        free_kmsg_rights(m);
        free_kmsg(m);
        r = MACH_RCV_TOO_LARGE;
        break;
      }

      from->head = m->next;
      if (!from->head)
        from->tail = 0;
      from->count--;
      wake_port(from); /* a sender that waits for room */
      copyout_kmsg(m, msg, from->name, from->seqno++, option, from->context);
      free_kmsg(m);
      r = 0;
      break;
    }

    {
      unsigned long us = wait_us(timed, deadline);
      volatile int* word = p ? &p->seq : &s->seq;
      int v = *word;

      if (us == 0) {
        r = MACH_RCV_TIMED_OUT;
        break;
      }
      wait_word(word, v, until_timer(us, due));
    }
  }

  if (p)
    port_unref(p);
  else
    pset_unref(s);
  ipc_unlock();
  return r;
}

kern_t mach_msg_overwrite(void* msg, unsigned option, unsigned send_size, unsigned rcv_size, name_t rcv_name,
                          unsigned timeout, name_t notify_port, void* rcv_msg, unsigned rcv_limit) {
  kern_t r;

  (void)notify_port;
  (void)rcv_limit;
  if (option & MACH_SEND_MSG) {
    r = do_send(msg, option, send_size, timeout);
    if (r != 0)
      return r;
  }

  if (option & MACH_RCV_MSG)
    return do_receive(rcv_msg ? rcv_msg : msg, option, rcv_size, rcv_name, timeout);
  return 0;
}

kern_t mach_msg(void* msg, unsigned option, unsigned send_size, unsigned rcv_size, name_t rcv_name, unsigned timeout,
                name_t notify_port) {
  return mach_msg_overwrite(msg, option, send_size, rcv_size, rcv_name, timeout, notify_port, 0, 0);
}

kern_t mach_msg_send(void* msg) {
  header h;

  memcpy(&h, msg, sizeof h);
  return mach_msg(msg, MACH_SEND_MSG, h.size, 0, 0, 0, 0);
}

kern_t mach_msg_receive(void* msg) {
  header h;

  memcpy(&h, msg, sizeof h);
  return mach_msg(msg, MACH_RCV_MSG, 0, h.size, h.local, 0, 0);
}

kern_t mach_port_deallocate(name_t task, name_t name);
kern_t mach_port_mod_refs(name_t task, name_t name, int right, int delta);

static void destroy_name(name_t name, unsigned disp) {
  if (!name || name == PORT_DEAD)
    return;
  switch (disp) {
    case MOVE_SEND:
    case MOVE_SEND_ONCE:
      mach_port_deallocate(mach_task_self_, name);
      break;
    case MOVE_RECEIVE:
      mach_port_mod_refs(mach_task_self_, name, MACH_PORT_RIGHT_RECEIVE, -1);
      break;
  }
}

/* Releases the rights and the out-of-line memory of a received message. msgh_local_port holds no right: the receive
   took the destination right. */
void mach_msg_destroy(void* msg) {
  header h;
  unsigned char* b = msg;
  unsigned n, i, j, off = sizeof h;

  memcpy(&h, msg, sizeof h);
  destroy_name(h.remote, h.bits & 0x1f);
  if (!(h.bits & BITS_COMPLEX))
    return;

  memcpy(&n, b + off, 4);
  off += 4;
  for (i = 0; i < n; i++) {
    unsigned char* d = b + off;

    if (d[11] == DESC_PORT) {
      name_t pn;

      memcpy(&pn, d, 4);
      destroy_name(pn, d[10]);
    } else if (d[11] == DESC_OOL || d[11] == DESC_OOL_VOLATILE) {
      void* a;
      unsigned sz;

      get_ool(d, &a, &sz);
      if (sz)
        vm_deallocate(mach_task_self_, (unsigned long)a, sz);
    } else if (d[11] == DESC_OOL_PORTS) {
      void* a;
      unsigned cnt;

      get_ool(d, &a, &cnt);
      for (j = 0; j < cnt; j++) {
        name_t pn;

        memcpy(&pn, (char*)a + 4 * j, 4);
        destroy_name(pn, d[10]);
      }
      if (cnt)
        vm_deallocate(mach_task_self_, (unsigned long)a, 4ul * cnt);
    }
    off += desc_size(d[11]);
  }
}

static kern_t new_receive(name_t want, name_t* out);
static void drop_receive(struct entry* e);

/* ---- Sources of libdispatch (dispatch/kevent-local.c) */

/* The state of NAME for a source on its messages (a receive right or a port set), or with DEAD_NAMES for one that
   waits until the port of a send right dies: 1 if there is an event, 0 if not, -1 if NAME no longer stands for what
   it was at the first call, when *ID was 0. After a 0, WORD (the same for all calls) changes with the next event.
   *DUE is the time of a timer port as in check_timer. */
int mrun_mach_poll(name_t name, int dead_names, unsigned long long* id, unsigned long long* due, volatile int* word) {
  struct entry* e;
  int r = -1;

  ipc_lock();
  watch_word = word;
  e = lookup(name);
  if (e && !*id)
    *id = e->id;

  if (!e || e->id != *id) {
    r = -1;
  } else if (dead_names) {
    r = (e->type & T_DEAD_NAME) != 0;
    if (!r && e->port)
      e->port->watched = 1;
  } else if (e->type & T_PORT_SET) {
    r = oldest_member(e->set, due) != 0;
    e->set->watched = !r;
  } else if (e->type & T_RECEIVE) {
    check_timer(e->port, due);
    r = e->port->head != 0;
    if (!r)
      e->port->watched = 1;
  }
  ipc_unlock();
  return r;
}

/* Waits until *WORD differs from VAL, at most US microseconds, and takes part in reading the socket meanwhile. The
   other side changes the word and calls mrun_mach_wake. */
void mrun_mach_wait(volatile int* word, int val, unsigned long us) {
  ipc_lock();
  if (*word == val)
    wait_word(word, val, us);
  ipc_unlock();
}

void mrun_mach_wake(volatile int* word) {
  ipc_lock();
  wake_word(word);
  ipc_unlock();
}

/* A port that only wakes the run loop (the main queue of libdispatch): a queue of one message without contents. */
name_t mrun_mach_signal_port(void) {
  name_t n = 0;

  ipc_lock();
  if (new_receive(0, &n) == 0)
    find(n)->port->qlimit = 1;
  ipc_unlock();
  return n;
}

void mrun_mach_signal_port_free(name_t name) {
  struct entry* e;

  ipc_lock();
  e = lookup(name);
  if (e && (e->type & T_RECEIVE))
    drop_receive(e);
  ipc_unlock();
}

/* An empty message to port P of this task. */
static void signal_port(struct port* p, unsigned size) {
  struct kmsg* m = alloc_kmsg(0, size);

  if (!m)
    return;
  p->refs++;
  p->sorights++;
  m->dest.port = p;
  m->dest.type = 'O';
  enqueue(p, m);
}

void mrun_mach_signal(name_t name) {
  struct entry* e;

  ipc_lock();
  e = lookup(name);
  if (e && (e->type & T_RECEIVE) && !e->port->head)
    signal_port(e->port, 0);
  ipc_unlock();
}

/* ---- Timer ports: a receive right that gets a message when the time has come (<mach/mk_timer.h> of xnu) */

name_t mk_timer_create(void) {
  name_t n = 0;

  ipc_lock();
  if (new_receive(0, &n) == 0)
    find(n)->port->is_timer = 1;
  ipc_unlock();
  return n;
}

/* The port of a timer, with the lock held, or 0 without it. */
static struct port* timer_port(name_t name) {
  struct entry* e;

  ipc_lock();
  e = lookup(name);
  if (e && (e->type & T_RECEIVE) && e->port->is_timer)
    return e->port;
  ipc_unlock();
  return 0;
}

kern_t mk_timer_destroy(name_t name) {
  if (!timer_port(name))
    return KERN_INVALID_ARGUMENT;
  drop_receive(find(name));
  ipc_unlock();
  return 0;
}

kern_t mk_timer_arm(name_t name, unsigned long long expire_time) {
  struct port* p = timer_port(name);

  if (!p)
    return KERN_INVALID_ARGUMENT;
  p->timer_due = expire_time ? expire_time : 1;
  wake_port(p); /* a thread that waits looks at the time again */
  ipc_unlock();
  return 0;
}

kern_t mk_timer_cancel(name_t name, unsigned long long* result_time) {
  struct port* p = timer_port(name);

  if (!p)
    return KERN_INVALID_ARGUMENT;
  if (result_time)
    *result_time = p->timer_due;
  p->timer_due = 0;
  ipc_unlock();
  return 0;
}

/* ---- mach_port_* */

static kern_t new_receive(name_t want, name_t* out) {
  struct port* p;
  struct entry* e;

  if (want && find(want))
    return KERN_NAME_EXISTS;
  p = new_port();
  e = p ? new_entry(want) : 0;
  if (!e) {
    free(p);
    return KERN_RESOURCE_SHORTAGE;
  }

  p->refs = 1;
  p->has_receive = 1;
  p->name = e->name;
  e->type = T_RECEIVE;
  e->port = p;
  *out = e->name;
  return 0;
}

static kern_t allocate(name_t task, int right, name_t want, name_t* out) {
  struct entry* e;
  kern_t r = 0;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  if (want == PORT_DEAD)
    return KERN_INVALID_VALUE;

  ipc_lock();
  switch (right) {
    case MACH_PORT_RIGHT_RECEIVE:
      r = new_receive(want, out);
      break;
    case MACH_PORT_RIGHT_PORT_SET:
    case MACH_PORT_RIGHT_DEAD_NAME:
      if (want && find(want)) {
        r = KERN_NAME_EXISTS;
        break;
      }
      e = new_entry(want);
      if (!e) {
        r = KERN_RESOURCE_SHORTAGE;
        break;
      }
      if (right == MACH_PORT_RIGHT_DEAD_NAME) {
        e->type = T_DEAD_NAME;
        e->urefs = 1;
      } else {
        e->type = T_PORT_SET;
        e->set = calloc(1, sizeof *e->set);
        e->set->name = e->name;
        e->set->refs = 1;
      }
      *out = e->name;
      break;
    default:
      r = KERN_INVALID_VALUE;
  }
  ipc_unlock();
  return r;
}

kern_t mach_port_allocate(name_t task, int right, name_t* name) {
  return allocate(task, right, 0, name);
}

kern_t mach_port_allocate_name(name_t task, int right, name_t name) {
  name_t out;

  if (!name)
    return KERN_INVALID_VALUE;
  return allocate(task, right, name, &out);
}

name_t mach_reply_port(void) {
  name_t n = 0;

  return mach_port_allocate(mach_task_self_, MACH_PORT_RIGHT_RECEIVE, &n) == 0 ? n : 0;
}

static void destroy_set(struct entry* e) {
  struct pset* s = e->set;

  while (s->n)
    remove_from_set(s->members[s->n - 1], s);
  s->dead = 1;
  wake_set(s);
  pset_unref(s);
  remove_entry(e);
}

/* Removes the receive right of entry E: the port dies, the send rights of the task become dead names. */
static void drop_receive(struct entry* e) {
  struct port* p = e->port;

  /* destroy_port may release the lock while a notification waits for room at another process. E is not used after
     that. A send right becomes a dead name in the next lookup. */
  e->type &= ~T_RECEIVE;
  if (e->type) {
    p->refs++;
  } else {
    p->name = 0;
    remove_entry(e);
  }
  destroy_port(p);
  port_unref(p);
}

/* Removes entry E of a port with all its rights. E goes first, for the reason given in drop_receive. */
static void drop_entry(struct entry* e) {
  struct port* p = e->port;
  unsigned type = e->type;

  p->name = 0;
  remove_entry(e);
  if (type & T_SEND)
    drop_send(p);
  if (type & T_RECEIVE)
    destroy_port(p);
  port_unref(p);
}

static void drop_send_once(struct entry* e) {
  struct right r = {e->port, 'O'};

  remove_entry(e);
  release_right(r);
}

kern_t mach_port_mod_refs(name_t task, name_t name, int right, int delta) {
  struct entry* e;
  kern_t r = 0;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  ipc_lock();
  e = lookup(name);
  if (!e) {
    ipc_unlock();
    return KERN_INVALID_NAME;
  }

  switch (right) {
    case MACH_PORT_RIGHT_SEND:
      if (!(e->type & T_SEND)) {
        r = (e->type & T_DEAD_NAME) && delta <= 0 ? 0 : KERN_INVALID_RIGHT;
        if (r == 0 && delta < 0) {
          if ((int)e->urefs + delta < 0)
            r = KERN_INVALID_VALUE;
          else if ((e->urefs += delta) == 0)
            remove_entry(e);
        }
        break;
      }
      if ((int)e->urefs + delta < 0) {
        r = KERN_INVALID_VALUE;
        break;
      }
      e->urefs += delta;
      if (e->urefs == 0) {
        struct port* p = e->port;

        e->type &= ~T_SEND;
        if (!e->type) {
          p->name = 0;
          remove_entry(e);
          drop_send(p);
          port_unref(p);
        } else {
          drop_send(p);
        }
      }
      break;
    case MACH_PORT_RIGHT_RECEIVE:
      if (!(e->type & T_RECEIVE))
        r = KERN_INVALID_RIGHT;
      else if (delta > 0 || delta < -1)
        r = KERN_INVALID_VALUE;
      else if (delta == -1)
        drop_receive(e);
      break;
    case MACH_PORT_RIGHT_SEND_ONCE:
      if (!(e->type & T_SEND_ONCE))
        r = KERN_INVALID_RIGHT;
      else if (delta > 0 || delta < -1)
        r = KERN_INVALID_VALUE;
      else if (delta == -1)
        drop_send_once(e);
      break;
    case MACH_PORT_RIGHT_PORT_SET:
      if (!(e->type & T_PORT_SET))
        r = KERN_INVALID_RIGHT;
      else if (delta > 0 || delta < -1)
        r = KERN_INVALID_VALUE;
      else if (delta == -1)
        destroy_set(e);
      break;
    case MACH_PORT_RIGHT_DEAD_NAME:
      if (!(e->type & T_DEAD_NAME))
        r = KERN_INVALID_RIGHT;
      else if ((int)e->urefs + delta < 0)
        r = KERN_INVALID_VALUE;
      else if ((e->urefs += delta) == 0)
        remove_entry(e);
      break;
    default:
      r = KERN_INVALID_VALUE;
  }
  ipc_unlock();
  return r;
}

kern_t mach_port_deallocate(name_t task, name_t name) {
  struct entry* e;
  int right;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  if (!name || name == PORT_DEAD)
    return 0;
  ipc_lock();
  e = lookup(name);
  if (!e) {
    ipc_unlock();
    return name < FIRST_NAME ? 0 : KERN_INVALID_NAME;
  }

  right = (e->type & T_SEND) ? MACH_PORT_RIGHT_SEND : (e->type & T_SEND_ONCE) ? MACH_PORT_RIGHT_SEND_ONCE
        : (e->type & T_DEAD_NAME) ? MACH_PORT_RIGHT_DEAD_NAME : -1;
  ipc_unlock();
  return right < 0 ? KERN_INVALID_RIGHT : mach_port_mod_refs(task, name, right, -1);
}

kern_t mach_port_destroy(name_t task, name_t name) {
  struct entry* e;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  ipc_lock();
  e = lookup(name);
  if (!e) {
    ipc_unlock();
    return name < FIRST_NAME ? 0 : KERN_INVALID_NAME;
  }

  if (e->type & T_PORT_SET) {
    destroy_set(e);
  } else if (e->type & T_SEND_ONCE) {
    drop_send_once(e);
  } else if (e->type & T_DEAD_NAME) {
    remove_entry(e);
  } else {
    drop_entry(e);
  }
  ipc_unlock();
  return 0;
}

kern_t mach_port_get_refs(name_t task, name_t name, int right, unsigned* refs) {
  struct entry* e;
  kern_t r = 0;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  ipc_lock();
  e = lookup(name);
  if (!e) {
    r = KERN_INVALID_NAME;
  } else {
    switch (right) {
      case MACH_PORT_RIGHT_SEND:
        *refs = (e->type & T_SEND) ? e->urefs : 0;
        break;
      case MACH_PORT_RIGHT_RECEIVE:
        *refs = (e->type & T_RECEIVE) != 0;
        break;
      case MACH_PORT_RIGHT_SEND_ONCE:
        *refs = (e->type & T_SEND_ONCE) != 0;
        break;
      case MACH_PORT_RIGHT_PORT_SET:
        *refs = (e->type & T_PORT_SET) != 0;
        break;
      case MACH_PORT_RIGHT_DEAD_NAME:
        *refs = (e->type & T_DEAD_NAME) ? e->urefs : 0;
        break;
      default:
        r = KERN_INVALID_VALUE;
    }
  }
  ipc_unlock();
  return r;
}

kern_t mach_port_type(name_t task, name_t name, unsigned* type) {
  struct entry* e;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  ipc_lock();
  e = lookup(name);
  if (e)
    *type = e->type;
  ipc_unlock();
  return e ? 0 : KERN_INVALID_NAME;
}

/* The names of the task and their types, as two arrays of vm_allocate. */
kern_t mach_port_names(name_t task, name_t** names, unsigned* ncount, unsigned** types, unsigned* tcount) {
  unsigned n = 0, i, k = 0;
  unsigned long a = 0, b = 0;
  struct entry* e;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  ipc_lock();
  for (i = 0; i < NBUCKETS; i++)
    for (e = buckets[i]; e; e = e->next) {
      check_dead(e);
      n++;
    }
  if (n && (vm_allocate(task, &a, 4ul * n, 1) || vm_allocate(task, &b, 4ul * n, 1))) {
    ipc_unlock();
    return KERN_RESOURCE_SHORTAGE;
  }
  for (i = 0; i < NBUCKETS; i++)
    for (e = buckets[i]; e; e = e->next, k++) {
      ((name_t*)a)[k] = e->name;
      ((unsigned*)b)[k] = e->type;
    }
  ipc_unlock();
  *names = (name_t*)a;
  *types = (unsigned*)b;
  *ncount = *tcount = n;
  return 0;
}

kern_t mach_port_insert_right(name_t task, name_t name, name_t poly, unsigned poly_type) {
  struct entry* e;
  struct port* p;
  kern_t r = 0;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  if (!name || name == PORT_DEAD || !port_disp(poly_type))
    return KERN_INVALID_VALUE;

  ipc_lock();
  if (check_copyin(poly, poly_type, 1)) {
    r = lookup(poly) ? KERN_INVALID_RIGHT : KERN_INVALID_NAME;
    ipc_unlock();
    return r;
  }

  p = lookup(poly)->port;
  e = find(name);

  if (name == poly && (poly_type == MOVE_RECEIVE || poly_type == MOVE_SEND)) {
    ipc_unlock();
    return 0; /* the right stays under its name */
  }

  if (poly_type == MAKE_SEND_ONCE || poly_type == MOVE_SEND_ONCE) {
    if (e && name != poly) {
      r = KERN_NAME_EXISTS;
    } else if (name == poly && poly_type == MAKE_SEND_ONCE) {
      r = KERN_NAME_EXISTS;
    } else if (name == poly) {
      r = 0; /* the send-once right stays where it is */
    } else {
      struct right rt = copyin(poly, poly_type);
      struct entry* ne = new_entry(name);

      ne->type = T_SEND_ONCE;
      ne->urefs = 1;
      ne->port = rt.port;
    }
  } else if (p->name && p->name != name) {
    r = KERN_RIGHT_EXISTS;
  } else if (!p->name && e) {
    r = KERN_NAME_EXISTS;
  } else if (p->name == name) {
    struct right rt = copyin(poly, poly_type);

    copyout(rt);
  } else {
    /* The port has no name in this task: the right goes under NAME. */
    struct right rt = copyin(poly, poly_type);
    struct entry* ne = new_entry(name);

    ne->type = rt.type == 'S' ? T_SEND : T_RECEIVE;
    ne->urefs = rt.type == 'S';
    ne->port = rt.port;
    rt.port->name = name;
  }
  ipc_unlock();
  return r;
}

kern_t mach_port_extract_right(name_t task, name_t name, unsigned msgt_name, name_t* poly, unsigned* poly_type) {
  struct right rt;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  if (!port_disp(msgt_name))
    return KERN_INVALID_VALUE;
  ipc_lock();
  if (check_copyin(name, msgt_name, 1)) {
    kern_t r = lookup(name) ? KERN_INVALID_RIGHT : KERN_INVALID_NAME;

    ipc_unlock();
    return r;
  }
  /* The task is the receiver too: the right comes back under a name of the task. */
  rt = copyin(name, msgt_name);
  *poly_type = received_disp(rt.type);
  *poly = copyout(rt);
  ipc_unlock();
  return 0;
}

/* ---- Port sets */

static kern_t member_and_set(name_t member, name_t set, struct entry** me, struct entry** se) {
  *me = lookup(member);
  *se = set ? lookup(set) : 0;
  if (!*me || (set && !*se))
    return KERN_INVALID_NAME;
  if (!((*me)->type & T_RECEIVE) || (set && !((*se)->type & T_PORT_SET)))
    return KERN_INVALID_RIGHT;
  return 0;
}

static void* grow(void* a, unsigned n, unsigned* cap) {
  void* p;

  if (n < *cap)
    return a;
  p = realloc(a, (*cap ? 2 * *cap : 4) * sizeof(void*));
  if (p)
    *cap = *cap ? 2 * *cap : 4;
  return p;
}

static kern_t add_to_set(struct port* p, struct pset* s) {
  struct port** m = grow(s->members, s->n, &s->cap);
  struct pset** sets;

  if (!m)
    return KERN_RESOURCE_SHORTAGE;
  s->members = m;
  sets = grow(p->sets, p->nsets, &p->capsets);
  if (!sets)
    return KERN_RESOURCE_SHORTAGE;
  p->sets = sets;
  s->members[s->n++] = p;
  p->sets[p->nsets++] = s;
  wake_set(s);
  return 0;
}

/* Takes the port out of all its sets and puts it into the set AFTER, if one is given. */
kern_t mach_port_move_member(name_t task, name_t member, name_t after) {
  struct entry *me, *se;
  kern_t r;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  ipc_lock();
  r = member_and_set(member, after, &me, &se);
  if (r == 0) {
    remove_from_sets(me->port);
    if (se)
      r = add_to_set(me->port, se->set);
  }
  ipc_unlock();
  return r;
}

kern_t mach_port_insert_member(name_t task, name_t member, name_t set) {
  struct entry *me, *se;
  kern_t r;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  if (!set)
    return KERN_INVALID_NAME;
  ipc_lock();
  r = member_and_set(member, set, &me, &se);
  if (r == 0)
    r = in_set(me->port, se->set) ? KERN_ALREADY_IN_SET : add_to_set(me->port, se->set);
  ipc_unlock();
  return r;
}

kern_t mach_port_extract_member(name_t task, name_t member, name_t set) {
  struct entry *me, *se;
  kern_t r;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  if (!set)
    return KERN_INVALID_NAME;
  ipc_lock();
  r = member_and_set(member, set, &me, &se);
  if (r == 0) {
    if (in_set(me->port, se->set))
      remove_from_set(me->port, se->set);
    else
      r = KERN_NOT_IN_SET;
  }
  ipc_unlock();
  return r;
}

kern_t mach_port_get_set_status(name_t task, name_t set, name_t** members, unsigned* count) {
  struct entry* e;
  unsigned long a = 0;
  unsigned i, n;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  ipc_lock();
  e = lookup(set);
  if (!e || !(e->type & T_PORT_SET)) {
    ipc_unlock();
    return e ? KERN_INVALID_RIGHT : KERN_INVALID_NAME;
  }
  n = e->set->n;
  if (vm_allocate(task, &a, n ? 4ul * n : 4, 1) != 0) {
    ipc_unlock();
    return KERN_RESOURCE_SHORTAGE;
  }
  for (i = 0; i < n; i++)
    ((name_t*)a)[i] = e->set->members[i]->name;
  ipc_unlock();
  *members = (name_t*)a;
  *count = n;
  return 0;
}

/* ---- Attributes, context, guards */

#define LIMITS_INFO 1
#define RECEIVE_STATUS 2
#define DNREQUESTS_SIZE 3
#define TEMPOWNER 4
#define INFO_EXT 7

static void fill_status(struct port* p, unsigned* st) {
  st[0] = p->nsets ? p->sets[0]->name : 0; /* mps_pset */
  st[1] = p->seqno;
  st[2] = p->mscount;
  st[3] = p->qlimit;
  st[4] = p->count;
  st[5] = p->sorights;
  st[6] = p->srights > 0;
  st[7] = p->pdrequest.port != 0;
  st[8] = p->nsrequest.port != 0;
  st[9] = 0; /* mps_flags */
}

kern_t mach_port_get_attributes(name_t task, name_t name, int flavor, int* info, unsigned* count) {
  struct entry* e;
  kern_t r = 0;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  ipc_lock();
  e = lookup(name);
  if (!e) {
    r = KERN_INVALID_NAME;
  } else if (!(e->type & T_RECEIVE)) {
    r = KERN_INVALID_RIGHT;
  } else {
    struct port* p = e->port;

    switch (flavor) {
      case LIMITS_INFO:
        if (*count < 1) {
          r = KERN_FAILURE;
          break;
        }
        info[0] = (int)p->qlimit;
        *count = 1;
        break;
      case RECEIVE_STATUS:
        if (*count < 10) {
          r = KERN_FAILURE;
          break;
        }
        fill_status(p, (unsigned*)info);
        *count = 10;
        break;
      case DNREQUESTS_SIZE:
        if (*count < 1) {
          r = KERN_FAILURE;
          break;
        }
        info[0] = 0;
        *count = 1;
        break;
      case INFO_EXT:
        if (*count < 17) {
          r = KERN_FAILURE;
          break;
        }
        memset(info, 0, 17 * 4);
        fill_status(p, (unsigned*)info);
        *count = 17;
        break;
      default:
        r = KERN_INVALID_ARGUMENT;
    }
  }
  ipc_unlock();
  return r;
}

kern_t mach_port_set_attributes(name_t task, name_t name, int flavor, int* info, unsigned count) {
  struct entry* e;
  kern_t r = 0;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  ipc_lock();
  e = lookup(name);
  if (!e) {
    r = KERN_INVALID_NAME;
  } else if (!(e->type & T_RECEIVE)) {
    r = KERN_INVALID_RIGHT;
  } else if (flavor == LIMITS_INFO) {
    if (count < 1 || (unsigned)info[0] > QLIMIT_MAX) {
      r = KERN_INVALID_VALUE;
    } else {
      e->port->qlimit = (unsigned)info[0];
      wake_port(e->port); /* senders that wait for room */
    }
  } else if (flavor != DNREQUESTS_SIZE && flavor != TEMPOWNER) {
    r = KERN_INVALID_ARGUMENT;
  }
  ipc_unlock();
  return r;
}

static kern_t receive_port(name_t task, name_t name, struct port** p) {
  struct entry* e;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  e = lookup(name);
  if (!e)
    return KERN_INVALID_NAME;
  if (!(e->type & T_RECEIVE))
    return KERN_INVALID_RIGHT;
  *p = e->port;
  return 0;
}

kern_t mach_port_set_context(name_t task, name_t name, context_t context) {
  struct port* p;
  kern_t r;

  ipc_lock();
  r = receive_port(task, name, &p);
  if (r == 0) {
    if (p->guarded)
      r = KERN_INVALID_ARGUMENT;
    else
      p->context = context;
  }
  ipc_unlock();
  return r;
}

kern_t mach_port_get_context(name_t task, name_t name, context_t* context) {
  struct port* p;
  kern_t r;

  ipc_lock();
  r = receive_port(task, name, &p);
  if (r == 0)
    *context = p->guarded ? 0 : (context_t)p->context;
  ipc_unlock();
  return r;
}

kern_t mach_port_guard(name_t task, name_t name, context_t guard, int strict) {
  struct port* p;
  kern_t r;

  (void)strict;
  ipc_lock();
  r = receive_port(task, name, &p);
  if (r == 0) {
    if (p->guarded) {
      r = KERN_INVALID_ARGUMENT;
    } else {
      p->guarded = 1;
      p->context = guard;
    }
  }
  ipc_unlock();
  return r;
}

kern_t mach_port_unguard(name_t task, name_t name, context_t guard) {
  struct port* p;
  kern_t r;

  ipc_lock();
  r = receive_port(task, name, &p);
  if (r == 0) {
    if (!p->guarded || p->context != guard) {
      r = KERN_INVALID_ARGUMENT;
    } else {
      p->guarded = 0;
      p->context = 0;
    }
  }
  ipc_unlock();
  return r;
}

/* ---- mach_port_construct and mach_port_destruct */

#define MPO_CONTEXT_AS_GUARD 0x01
#define MPO_QLIMIT 0x02
#define MPO_INSERT_SEND_RIGHT 0x10

struct port_options {
  unsigned flags, qlimit;
};

kern_t mach_port_construct(name_t task, const struct port_options* o, context_t context, name_t* name) {
  struct entry* e;
  kern_t r;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  if ((o->flags & MPO_QLIMIT) && o->qlimit > QLIMIT_MAX)
    return KERN_INVALID_VALUE;

  ipc_lock();
  r = new_receive(0, name);
  if (r == 0) {
    e = find(*name);
    if (o->flags & MPO_QLIMIT)
      e->port->qlimit = o->qlimit;
    if (o->flags & MPO_CONTEXT_AS_GUARD)
      e->port->guarded = 1;
    e->port->context = context;
    if (o->flags & MPO_INSERT_SEND_RIGHT) {
      e->type |= T_SEND;
      e->urefs = 1;
      e->port->srights++;
      e->port->mscount++;
    }
  }
  ipc_unlock();
  return r;
}

kern_t mach_port_destruct(name_t task, name_t name, int srdelta, context_t guard) {
  struct entry* e;
  kern_t r;
  struct port* p;

  ipc_lock();
  r = receive_port(task, name, &p);
  if (r == 0 && srdelta > 0)
    r = KERN_INVALID_VALUE;
  if (r == 0 && p->guarded && p->context != guard)
    r = KERN_INVALID_ARGUMENT;
  e = r == 0 ? find(name) : 0;
  if (r == 0 && srdelta && (!(e->type & T_SEND) || (int)e->urefs + srdelta < 0))
    r = KERN_INVALID_VALUE;
  if (r == 0) {
    if (srdelta && (e->urefs += srdelta) == 0)
      drop_entry(e);
    else
      drop_receive(e);
  }
  ipc_unlock();
  return r;
}

/* ---- Notifications */

kern_t mach_port_request_notification(name_t task, name_t name, int id, unsigned sync, name_t notify_name,
                                      unsigned notify_disp, name_t* previous) {
  struct entry* e;
  struct right nr = {0, 0}, old = {0, 0};
  kern_t r = 0;

  if (task != mach_task_self_)
    return KERN_INVALID_TASK;
  if (notify_name && notify_disp != MAKE_SEND_ONCE && notify_disp != MOVE_SEND_ONCE)
    return KERN_INVALID_VALUE;

  ipc_lock();
  e = lookup(name);
  if (!e) {
    ipc_unlock();
    return KERN_INVALID_NAME;
  }
  if (notify_name && check_copyin(notify_name, notify_disp, 1)) {
    ipc_unlock();
    return KERN_INVALID_CAPABILITY;
  }

  switch (id) {
    case NOTIFY_NO_SENDERS:
    case NOTIFY_PORT_DESTROYED:
      if (!(e->type & T_RECEIVE)) {
        r = KERN_INVALID_RIGHT;
        break;
      }
      if (notify_name)
        nr = copyin(notify_name, notify_disp);
      if (id == NOTIFY_NO_SENDERS) {
        old = e->port->nsrequest;
        e->port->nsrequest = nr;
        if (nr.port && e->port->srights == 0 && e->port->mscount >= sync)
          send_no_senders(e->port);
      } else {
        old = e->port->pdrequest;
        e->port->pdrequest = nr;
      }
      break;
    case NOTIFY_DEAD_NAME:
      if (e->type & T_DEAD_NAME) {
        if (!sync) {
          r = KERN_INVALID_ARGUMENT;
          break;
        }
        /* the port is dead already: the notification comes at once */
        if (notify_name) {
          unsigned char b[12];

          nr = copyin(notify_name, notify_disp);
          e->urefs++;
          ndr_body(b, name);
          notify(nr, NOTIFY_DEAD_NAME, b, sizeof b);
        }
        break;
      }
      if (!(e->type & (T_SEND | T_SEND_ONCE | T_RECEIVE))) {
        r = KERN_INVALID_RIGHT;
        break;
      }
      {
        struct dnreq **pp = &e->port->dnrequests, *d;

        for (; *pp; pp = &(*pp)->next)
          if ((*pp)->name == name)
            break;
        if (*pp) {
          d = *pp;
          old = d->notify;
          *pp = d->next;
          free(d);
        }
        if (notify_name) {
          d = calloc(1, sizeof *d);
          if (!d) {
            r = KERN_RESOURCE_SHORTAGE;
            break;
          }
          d->name = name;
          d->notify = copyin(notify_name, notify_disp);
          d->next = e->port->dnrequests;
          e->port->dnrequests = d;
        }
      }
      break;
    default:
      r = KERN_INVALID_VALUE;
  }

  if (r == 0)
    *previous = old.port ? copyout(old) : 0;
  ipc_unlock();
  return r;
}

/* ---- MIG reply ports and the special ports of the task */

extern int mrun_private_key_create(unsigned long*, void (*)(void*)); /* pthread-stubs.c */
static pthread_key_t reply_key;
static int reply_key_made;
static pthread_once_t reply_once = PTHREAD_ONCE_INIT;

static void reply_key_init(void) {
  mrun_private_key_create(&reply_key, 0);
  reply_key_made = 1;
}

name_t mig_get_reply_port(void) {
  name_t p;

  pthread_once(&reply_once, reply_key_init);
  p = (name_t)(uintptr_t)pthread_getspecific(reply_key);
  if (!p) {
    p = mach_reply_port();
    pthread_setspecific(reply_key, (void*)(uintptr_t)p);
  }
  return p;
}

void mig_dealloc_reply_port(name_t port) {
  pthread_once(&reply_once, reply_key_init);
  if ((name_t)(uintptr_t)pthread_getspecific(reply_key) == port)
    pthread_setspecific(reply_key, 0);
  mach_port_mod_refs(mach_task_self_, port, MACH_PORT_RIGHT_RECEIVE, -1);
}

void mig_put_reply_port(name_t port) {
  (void)port;
}

int mig_strncpy(char* dest, const char* src, int len) {
  int i;

  if (len <= 0)
    return 0;
  for (i = 1; i < len && *src; i++)
    *dest++ = *src++;
  *dest = 0;
  return i;
}

void mig_allocate(unsigned long* addr, unsigned long size) {
  if (vm_allocate(mach_task_self_, addr, size, 1) != 0)
    *addr = 0;
}

void mig_deallocate(unsigned long addr, unsigned long size) {
  vm_deallocate(mach_task_self_, addr, size);
}

#define TASK_KERNEL_PORT 1
#define TASK_HOST_PORT 2
#define TASK_BOOTSTRAP_PORT 4

extern name_t mach_host_self(void);

kern_t task_get_special_port(name_t task, int which, name_t* port) {
  if (task != mach_task_self_)
    return KERN_INVALID_ARGUMENT;
  switch (which) {
    case TASK_KERNEL_PORT:
      *port = mach_task_self_;
      break;
    case TASK_HOST_PORT:
      *port = mach_host_self();
      break;
    case TASK_BOOTSTRAP_PORT:
      *port = bootstrap_port;
      break;
    default:
      *port = 0;
  }
  return 0;
}

kern_t task_set_special_port(name_t task, int which, name_t port) {
  if (task != mach_task_self_)
    return KERN_INVALID_ARGUMENT;
  if (which == TASK_BOOTSTRAP_PORT)
    bootstrap_port = port;
  return 0;
}

/* ---- Other processes of the run

   A message to a port of another process goes as one datagram to the socket "p<pid>" of the run's directory, in a
   form that does not depend on the architecture (struct wire). A message larger than a datagram goes through a file
   "m<pid>.<n>" that the receiver deletes. */

#define WIRE_MSG 0x4d454d51u  /* a message */
#define WIRE_FILE 0x4d454d46u /* the message is in a file */
#define WIRE_DEAD 0x4d454d44u /* the port of a message (process, number) has died */
#define WIRE_PING 0x4d454d50u /* checks that the receiving process still exists; ignored */
#define WIRE_MAX 60000u

struct wire {
  unsigned magic, total;
  int dest_pid;
  unsigned dest_gid, dest_type;
  int reply_pid;
  unsigned reply_gid, reply_type, other_bits;
  int id;
  unsigned sender[8];
  unsigned ndesc, inline_size;
};

struct wire_right {
  int pid;
  unsigned gid, type; /* 0 none, 1 send, 2 send-once, 3 dead */
};

struct wire_desc {
  unsigned char type, disp, copy, dealloc;
  unsigned count;
};

struct export {
  struct export* next;
  struct port* port;
};

static int net_fd = -1;
static int net_state; /* 0 not tried, 1 the socket exists, -1 no directory */
static char net_dir[160];
static unsigned net_file_seq;
static struct export* exports[64]; /* every port with an identity, by identity */
static unsigned char* net_buf;

static int net_active(void) {
  return net_fd >= 0;
}

static void net_forget(void) {
  forget_names();
  if (net_fd >= 0)
    close(net_fd);
  net_fd = -1;
  net_state = 0;
  memset(exports, 0, sizeof exports);
}

static void sock_path(struct sockaddr_un* a, int pid) {
  memset(a, 0, sizeof *a);
  a->sun_family = AF_UNIX;
  snprintf(a->sun_path, sizeof a->sun_path, "%s/p%d", net_dir, pid);
}

struct reg;
static void reg_cleanup(void);
static void ipc_lock(void);
static void ipc_unlock(void);

static void net_exit(void) {
  struct sockaddr_un a;

  if (net_fd < 0)
    return;
  ipc_lock(); /* other threads may register names meanwhile */
  reg_cleanup();
  ipc_unlock();
  sock_path(&a, getpid());
  unlink(a.sun_path);
}

/* The socket of this process, made on first use. 0, or -1 when the run has no directory. */
static int net_init(void) {
  static int exit_registered;
  struct sockaddr_un a;
  struct waiter* w;
  long n;
  int fd, size = 1 << 20;

  if (net_state)
    return net_state > 0 ? 0 : -1;
  net_state = -1;

  n = mrun_mach_session(net_dir, sizeof net_dir - 16);
  if (n <= 0)
    return -1;
  net_dir[n] = 0;
  if (mkdir(net_dir, 0700) != 0 && errno != EEXIST)
    return -1;

  fd = socket(AF_UNIX, SOCK_DGRAM, 0);
  if (fd < 0)
    return -1;
  sock_path(&a, getpid());
  unlink(a.sun_path); /* a program that this one replaced with exec had the same pid */
  if (bind(fd, (struct sockaddr*)&a, sizeof a) != 0) {
    close(fd);
    return -1;
  }

  setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
  setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &size, sizeof size);
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
  fcntl(fd, F_SETFD, FD_CLOEXEC);
  if (!net_buf)
    net_buf = malloc(WIRE_MAX + 512);
  net_fd = fd;
  net_state = 1;
  /* The threads that already wait look at the socket from now on. */
  for (w = waiters; w; w = w->next)
    wake_word(w->word);
  if (!exit_registered) {
    exit_registered = 1;
    atexit(net_exit);
  }
  return 0;
}

static unsigned ident_hash(int pid, unsigned gid) {
  return ((unsigned)pid * 31u + gid) % 64;
}

static void add_ident(struct port* p) {
  struct export* x = calloc(1, sizeof *x);

  if (!x)
    return;
  p->refs++;
  x->port = p;
  x->next = exports[ident_hash(p->ident_pid, p->gid)];
  exports[ident_hash(p->ident_pid, p->gid)] = x;
}

static void export_port(struct port* p) {
  if (p->ident_pid)
    return;
  p->ident_pid = getpid();
  p->gid = next_gid++;
  add_ident(p);
}

static struct port* find_ident(int pid, unsigned gid) {
  struct export* x;

  for (x = exports[ident_hash(pid, gid)]; x; x = x->next)
    if (x->port->ident_pid == pid && x->port->gid == gid)
      return x->port;
  return 0;
}

static struct port* find_export(unsigned gid) {
  return find_ident(getpid(), gid);
}

/* Whether only the identity table still holds P and P is dead, or a port of another process that can get a new proxy. A
   port whose receive right has left this process stays: it forwards. */
static int unused_ident(const struct port* p) {
  if (p->refs != 1)
    return 0;
  return p->dead || (p->remote_pid && p->remote_pid == p->ident_pid && !p->dnrequests && !p->nsrequest.port);
}

static void unexport_unused(void) {
  unsigned i;

  for (i = 0; i < 64; i++) {
    struct export** pp = &exports[i];

    while (*pp) {
      struct export* x = *pp;

      if (unused_ident(x->port)) {
        *pp = x->next;
        port_unref(x->port);
        free(x);
      } else {
        pp = &x->next;
      }
    }
  }
}

static struct port* proxy_for(int pid, unsigned gid) {
  struct port* p = find_ident(pid, gid);

  if (p)
    return p;
  p = new_port();
  if (!p)
    return 0;
  p->remote_pid = pid;
  p->ident_pid = pid;
  p->gid = gid;
  add_ident(p);
  return p;
}

static void put_right(struct wire_right* w, struct right r) {
  struct port* p = r.port;

  memset(w, 0, sizeof *w);
  if (!p)
    return;
  w->type = p->dead ? 3 : r.type == 'S' ? 1 : r.type == 'O' ? 2 : 4;
  if (p->dead)
    return;
  export_port(p);
  w->pid = p->ident_pid;
  w->gid = p->gid;
}

/* A right that arrived from another process; a right to a dead port has no port (MACH_PORT_DEAD). A receive right
   makes the port with its identity local here: a proxy of it becomes the port. */
static struct right get_right(const struct wire_right* w) {
  struct right r = {0, 0};
  struct port* p;

  if (w->type < 1 || w->type > 4 || w->type == 3)
    return r;
  p = find_ident(w->pid, w->gid);
  if (!p && w->pid != getpid())
    p = proxy_for(w->pid, w->gid);
  if (!p || p->dead)
    return r;
  r.port = p;
  p->refs++;
  if (w->type == 4) {
    r.type = 'R';
    p->remote_pid = 0;
    p->has_receive = 1;
    return r;
  }
  r.type = w->type == 1 ? 'S' : 'O';
  if (r.type == 'S')
    p->srights++;
  else
    p->sorights++;
  return r;
}

static int remote_send(struct kmsg* m, int timed, unsigned long long deadline);

/* After a message left for process TO: rights to proxies went to it; the counts of rights to ports of this process
   stay, because the other process holds them now. A receive right that went makes the port a proxy that
   forwards to TO, also the messages that were queued. */
static void sent_right(struct right r, int to) {
  struct port* p = r.port;
  struct kmsg* m;

  if (!p)
    return;
  if (r.type == 'R') {
    p->remote_pid = to;
    p->has_receive = 0;
    while ((m = p->head) != 0) {
      p->head = m->next;
      p->count--;
      remote_send(m, 0, 0); /* takes care of the rights of M */
      free_kmsg(m);
    }
    p->tail = 0;
    wake_port(p);
  } else if (p->remote_pid) {
    if (r.type == 'S')
      p->srights--;
    else
      p->sorights--;
  }
  port_unref(p);
}

static unsigned pad4(unsigned n) {
  return (n + 3) & ~3u;
}

static unsigned char* serialize(struct kmsg* m, unsigned* len) {
  unsigned size = sizeof(struct wire) + pad4(m->inline_size), i, j;
  unsigned char *b, *o;
  struct wire w;

  for (i = 0; i < m->ndesc; i++) {
    struct kdesc* k = &m->desc[i];

    size += sizeof(struct wire_desc);
    if (k->type == DESC_PORT)
      size += sizeof(struct wire_right);
    else if (k->type == DESC_OOL_PORTS)
      size += k->count * sizeof(struct wire_right);
    else
      size += pad4(k->count);
  }

  b = malloc(size);
  if (!b)
    return 0;
  memset(&w, 0, sizeof w);
  w.magic = WIRE_MSG;
  w.total = size;
  w.dest_pid = m->dest.port->ident_pid;
  w.dest_gid = m->dest.port->gid;
  w.dest_type = m->dest.type == 'S' ? 1 : 2;
  {
    struct wire_right rr;

    put_right(&rr, m->reply);
    w.reply_pid = rr.pid;
    w.reply_gid = rr.gid;
    w.reply_type = rr.type;
  }
  w.other_bits = m->other_bits;
  w.id = m->id;
  memcpy(w.sender, m->sender, sizeof w.sender);
  w.ndesc = m->ndesc;
  w.inline_size = m->inline_size;
  memcpy(b, &w, sizeof w);
  o = b + sizeof w;

  for (i = 0; i < m->ndesc; i++) {
    struct kdesc* k = &m->desc[i];
    struct wire_desc d = {k->type, k->disp, k->copy, k->dealloc, k->count};

    memcpy(o, &d, sizeof d);
    o += sizeof d;
    if (k->type == DESC_PORT) {
      struct wire_right r;

      put_right(&r, k->r);
      memcpy(o, &r, sizeof r);
      o += sizeof r;
    } else if (k->type == DESC_OOL_PORTS) {
      for (j = 0; j < k->count; j++) {
        struct wire_right r;

        put_right(&r, k->ports ? k->ports[j] : (struct right){0, 0});
        memcpy(o, &r, sizeof r);
        o += sizeof r;
      }
    } else {
      if (k->count && k->data)
        memcpy(o, k->data, k->count);
      o += pad4(k->count);
    }
  }
  memcpy(o, m->inline_data, m->inline_size);
  *len = size;
  return b;
}

static struct kmsg* deserialize(const unsigned char* b, unsigned len) {
  struct wire w;
  struct kmsg* m;
  const unsigned char* o;
  const unsigned char* end = b + len;
  unsigned i, j;

  if (len < sizeof w)
    return 0;
  memcpy(&w, b, sizeof w);
  if (w.total != len || w.ndesc > 4096 || w.inline_size > len)
    return 0;

  m = alloc_kmsg(w.ndesc, w.inline_size);
  if (!m)
    return 0;
  m->id = w.id;
  m->other_bits = w.other_bits;
  memcpy(m->sender, w.sender, sizeof w.sender);
  {
    struct wire_right rr = {w.reply_pid, w.reply_gid, w.reply_type};

    m->reply = get_right(&rr);
  }

  o = b + sizeof w;
  for (i = 0; i < w.ndesc; i++) {
    struct kdesc* k = &m->desc[i];
    struct wire_desc d;

    if (o + sizeof d > end)
      goto bad;
    memcpy(&d, o, sizeof d);
    o += sizeof d;
    k->type = d.type;
    k->disp = d.disp;
    k->copy = d.copy;
    k->dealloc = d.dealloc;
    k->count = d.count;
    if (d.type == DESC_PORT) {
      struct wire_right r;

      if (o + sizeof r > end)
        goto bad;
      memcpy(&r, o, sizeof r);
      o += sizeof r;
      k->r = get_right(&r);
      k->count = 0;
    } else if (d.type == DESC_OOL_PORTS) {
      if (d.count > (unsigned)(end - o) / sizeof(struct wire_right))
        goto bad;
      k->ports = calloc(d.count ? d.count : 1, sizeof *k->ports);
      for (j = 0; j < d.count; j++) {
        struct wire_right r;

        memcpy(&r, o, sizeof r);
        o += sizeof r;
        if (k->ports)
          k->ports[j] = get_right(&r);
      }
    } else {
      if (pad4(d.count) > (unsigned)(end - o))
        goto bad;
      if (d.count) {
        k->data = malloc(d.count);
        if (k->data)
          memcpy(k->data, o, d.count);
      }
      o += pad4(d.count);
    }
  }
  if (w.inline_size > (unsigned)(end - o))
    goto bad;
  memcpy(m->inline_data, o, w.inline_size);
  return m;

bad:
  m->ndesc = i;
  free_kmsg_rights(m);
  free_kmsg(m);
  return 0;
}

static void deliver(const unsigned char* b, unsigned len) {
  struct wire w;
  struct port* p;
  struct kmsg* m;

  if (len < sizeof w)
    return;
  memcpy(&w, b, sizeof w);
  p = find_ident(w.dest_pid, w.dest_gid);
  m = deserialize(b, len);
  if (!m)
    return;
  if (!p || p->dead) {
    unsigned dead[3] = {WIRE_DEAD, (unsigned)w.dest_pid, w.dest_gid};
    struct sockaddr_un a;

    if (w.sender[5] && (int)w.sender[5] != getpid()) {
      sock_path(&a, (int)w.sender[5]);
      sendto(net_fd, dead, sizeof dead, SOCKET_FLAGS, (struct sockaddr*)&a, sizeof a);
    }
    free_kmsg_rights(m);
    free_kmsg(m);
    return;
  }
  m->dest.port = p;
  m->dest.type = w.dest_type == 1 ? 'S' : 'O';
  if (m->dest.type == 'S')
    p->srights++;
  else
    p->sorights++;
  p->refs++;
  if (p->remote_pid) { /* the receive right has moved on */
    remote_send(m, 0, 0);
    free_kmsg(m);
    return;
  }
  enqueue(p, m);
}

/* A port of another process that is watched (dead-name requests, send sources of libdispatch) dies when that process
   ends, as on Darwin, not only when a send to it fails: every 50 ms a waiting thread checks that the socket of the
   process is still there. Returns whether there is such a port. */
static int check_peers(void) {
  static unsigned long long last;
  unsigned long long t = now_ns();
  int due = t - last >= 50000000ull, found = 0;
  unsigned i;

  if (due)
    last = t;
  for (i = 0; i < 64; i++) {
    struct export* x;

    for (x = exports[i]; x; x = x->next) {
      struct port* p = x->port;
      struct sockaddr_un a;
      unsigned ping = WIRE_PING;

      if (!p->remote_pid || p->dead || (!p->dnrequests && !p->watched))
        continue;
      found = 1;
      if (!due)
        continue;
      sock_path(&a, p->remote_pid);
      if (sendto(net_fd, &ping, sizeof ping, SOCKET_FLAGS, (struct sockaddr*)&a, sizeof a) < 0 &&
          (errno == ENOENT || errno == ECONNREFUSED)) {
        p->refs++; /* keeps X in the list: the lock may be free for a moment, see drop_receive */
        destroy_port(p);
        p->refs--;
      }
    }
  }
  return found;
}

/* Reads what arrived on the socket into the queues. Called with the lock held. */
static void net_read(void) {
  for (;;) {
    ssize_t n = recv(net_fd, net_buf, WIRE_MAX + 512, SOCKET_FLAGS);
    unsigned magic;

    if (n < 0)
      break;
    if (n < (ssize_t)sizeof magic)
      continue;
    memcpy(&magic, net_buf, 4);
    if (magic == WIRE_MSG) {
      deliver(net_buf, (unsigned)n);
    } else if (magic == WIRE_DEAD && n == 12) {
      struct port* p;
      unsigned id[2];

      memcpy(id, net_buf + 4, sizeof id);
      p = find_ident((int)id[0], id[1]);
      if (p && p->remote_pid)
        destroy_port(p);
    } else if (magic == WIRE_FILE && n > 8) {
      unsigned total;
      unsigned char* b;
      int fd;

      memcpy(&total, net_buf + 4, 4);
      net_buf[n] = 0;
      fd = open((char*)net_buf + 8, O_RDONLY);
      unlink((char*)net_buf + 8);
      b = fd >= 0 ? malloc(total) : 0;
      if (b && pread(fd, b, total, 0) == (ssize_t)total)
        deliver(b, total);
      free(b);
      if (fd >= 0)
        close(fd);
    }
  }
  if (poller && poller->kicked) { /* that datagram may be gone now */
    poller->kicked = 0;
    wake_poller();
  }
}

/* net_read, and what is due from time to time. The result is that of check_peers. */
static int net_drain(void) {
  int watching;

  net_read();
  watching = check_peers();
  unexport_unused();
  return watching;
}

/* A datagram to the own socket ends the poll of the thread that waits there. */
static void wake_poller(void) {
  struct sockaddr_un a;
  unsigned ping = WIRE_PING;

  if (poller->kicked || !net_active())
    return;
  poller->kicked = 1;
  sock_path(&a, getpid());
  sendto(net_fd, &ping, sizeof ping, SOCKET_FLAGS, (struct sockaddr*)&a, sizeof a);
}

/* One thread at a time waits on the socket and reads the messages for all of them; the others wait on their words
   (wait_word hands the socket over). Called with the lock held. */
static void remote_wait(struct waiter* w, int val, unsigned long us) {
  struct pollfd pf = {net_fd, POLLIN, 0};
  unsigned long long deadline = us == NOTIMEOUT ? 0 : now_ns() + us * 1000ull;
  int r = 0;

  if (poller) {
    ipc_unlock();
    mrun_fwait_sig(w->word, (unsigned)val, us);
    ipc_lock();
    return;
  }

  for (;;) {
    int watching = net_drain();
    unsigned long left = wait_us(us != NOTIMEOUT, deadline);

    if (*w->word != val || left == 0 || r < 0)
      break;
    if (watching && left > 50000)
      left = 50000;
    w->kicked = 0;
    poller = w;
    ipc_unlock();
    r = poll(&pf, 1, left / 1000 >= 0x7fffffff ? -1 : (int)(left / 1000 + (left % 1000 != 0)));
    ipc_lock();
    if (poller != w) /* the child of a fork in a signal handler */
      return;
    poller = 0;
  }
}

/* Sends M (whose destination is a proxy) to its process. Takes care of the rights of M, unless it returns
   MACH_SEND_TIMED_OUT (only with TIMED). */
static int remote_send(struct kmsg* m, int timed, unsigned long long deadline) {
  struct port* dest = m->dest.port;
  struct sockaddr_un a;
  struct pollfd pf = {-1, POLLIN, 0};
  unsigned char* b;
  unsigned len, i;
  int r = 0;

  if (dest->dead) {
    r = MACH_SEND_INVALID_DEST;
    goto fail;
  }
  if (net_init() != 0) {
    r = MACH_SEND_INVALID_DEST;
    goto fail;
  }

  b = serialize(m, &len);
  if (!b) {
    r = MACH_SEND_NO_BUFFER;
    goto fail;
  }

  pf.fd = net_fd;
  sock_path(&a, dest->remote_pid);
  if (len > WIRE_MAX) {
    char path[200];
    unsigned hdr[2] = {WIRE_FILE, len};
    unsigned char small[8 + sizeof path];
    int fd;

    snprintf(path, sizeof path, "%s/m%d.%u", net_dir, (int)getpid(), net_file_seq++);
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || pwrite(fd, b, len, 0) != (ssize_t)len) {
      if (fd >= 0)
        close(fd);
      unlink(path);
      free(b);
      r = MACH_SEND_NO_BUFFER;
      goto fail;
    }
    close(fd);
    free(b);
    memcpy(small, hdr, 8);
    len = 8 + (unsigned)strlen(path);
    memcpy(small + 8, path, len - 8);
    b = malloc(len);
    if (b)
      memcpy(b, small, len);
    if (!b) {
      unlink(path);
      r = MACH_SEND_NO_BUFFER;
      goto fail;
    }
  }

  for (;;) {
    if (sendto(net_fd, b, len, SOCKET_FLAGS, (struct sockaddr*)&a, sizeof a) == (ssize_t)len)
      break;
    if (errno == EAGAIN || errno == ENOBUFS || errno == EINTR) {
      if (wait_us(timed, deadline) == 0) {
        r = MACH_SEND_TIMED_OUT;
        break;
      }
      /* The other process may be blocked too, in a send to this one. */
      ipc_unlock();
      poll(&pf, 1, 1);
      ipc_lock();
      net_read();
      continue;
    }
    /* the process has ended: its socket is gone */
    destroy_port(dest);
    r = MACH_SEND_INVALID_DEST;
    break;
  }

  if (r && len >= 8 && ((unsigned*)b)[0] == WIRE_FILE) {
    ((char*)b)[len < 200 ? len : 199] = 0;
    unlink((char*)b + 8);
  }
  free(b);
  if (r == MACH_SEND_TIMED_OUT)
    return r;
  if (r)
    goto fail;

  sent_right(m->dest, 0);
  sent_right(m->reply, 0);
  for (i = 0; i < m->ndesc; i++) {
    struct kdesc* k = &m->desc[i];
    unsigned j;

    if (k->type == DESC_PORT)
      sent_right(k->r, dest->remote_pid);
    else if (k->type == DESC_OOL_PORTS && k->ports)
      for (j = 0; j < k->count; j++)
        sent_right(k->ports[j], dest->remote_pid);
  }
  return 0;

fail:
  free_kmsg_rights(m);
  return r;
}

/* ---- The bootstrap name service

   A name registered by this process is in the list below, with a send right; with a directory for the run, there is
   also the file "n.<name>" with the process id and the number of the port. look_up checks that the process of a
   file still runs. */

struct reg {
  struct reg* next;
  char name[128];
  struct right right;
  int checked_in;
  int has_file;
};

static struct reg* regs;

static void forget_names(void) {
  regs = 0;
  if (reply_key_made)
    pthread_setspecific(reply_key, 0);
}

static void reg_file(char* path, size_t size, const char* name) {
  size_t n = (size_t)snprintf(path, size, "%s/n.", net_dir);

  for (; *name && n + 4 < size; name++) {
    unsigned char c = (unsigned char)*name;

    if (c == '/' || c == '%' || c < 0x20)
      n += (size_t)snprintf(path + n, size - n, "%%%02x", c);
    else
      path[n++] = (char)c;
  }
  path[n] = 0;
}

/* The process and port number of NAME in the directory; 0 when it is not there or its process has ended. */
static int read_reg_file(const char* name, int* pid, unsigned* gid) {
  char path[400], buf[64];
  int fd;
  ssize_t n;

  reg_file(path, sizeof path, name);
  fd = open(path, O_RDONLY);
  if (fd < 0)
    return 0;
  n = pread(fd, buf, sizeof buf - 1, 0);
  close(fd);
  if (n <= 0)
    return 0;
  buf[n] = 0;
  if (sscanf(buf, "%d %u", pid, gid) != 2)
    return 0;
  if (*pid != getpid() && kill(*pid, 0) != 0 && errno == ESRCH) {
    unlink(path);
    return 0;
  }
  if (*pid == getpid() && !find_export(*gid)) { /* left by a program that this one replaced with exec */
    unlink(path);
    return 0;
  }
  return 1;
}

static int write_reg_file(const char* name, struct port* p) {
  char path[400], tmp[400], buf[64];
  int fd, pid, ok;
  unsigned gid;

  export_port(p);
  pid = p->ident_pid;
  gid = p->gid;

  reg_file(path, sizeof path, name);
  snprintf(tmp, sizeof tmp, "%s/t%d.%u", net_dir, (int)getpid(), net_file_seq++);
  fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0)
    return -1;
  snprintf(buf, sizeof buf, "%d %u\n", pid, gid);
  ok = pwrite(fd, buf, strlen(buf), 0) == (ssize_t)strlen(buf);
  close(fd);
  /* link fails when the name exists: two processes cannot both register it */
  ok = ok && link(tmp, path) == 0;
  unlink(tmp);
  return ok ? 0 : -1;
}

static void reg_cleanup(void) {
  struct reg* r;
  char path[400];

  for (r = regs; r; r = r->next)
    if (r->has_file) {
      reg_file(path, sizeof path, r->name);
      unlink(path);
    }
}

static void drop_reg(struct reg** pp) {
  struct reg* r = *pp;

  *pp = r->next;
  if (r->has_file) {
    char path[400];

    reg_file(path, sizeof path, r->name);
    unlink(path);
  }
  release_right(r->right);
  free(r);
}

/* The names of a port that has died can be registered again. */
static void forget_port(struct port* p) {
  struct reg** pp = &regs;

  p->refs++;
  while (*pp)
    if ((*pp)->right.port == p)
      drop_reg(pp);
    else
      pp = &(*pp)->next;
  port_unref(p);
}

static struct reg* find_reg(const char* name) {
  struct reg* r;

  for (r = regs; r; r = r->next)
    if (!strncmp(r->name, name, sizeof r->name))
      return r;
  return 0;
}

static int name_taken(const char* name) {
  int pid;
  unsigned gid;

  if (find_reg(name))
    return 1;
  return net_init() == 0 && read_reg_file(name, &pid, &gid);
}

static kern_t add_reg(const char* name, struct right rt, int checked_in) {
  struct reg* r = calloc(1, sizeof *r);

  if (!r) {
    release_right(rt);
    return KERN_RESOURCE_SHORTAGE;
  }
  strncpy(r->name, name, sizeof r->name - 1);
  r->right = rt;
  r->checked_in = checked_in;
  if (net_init() == 0) {
    if (write_reg_file(name, rt.port) != 0) {
      release_right(rt);
      free(r);
      return BOOTSTRAP_NAME_IN_USE;
    }
    r->has_file = 1;
  }
  r->next = regs;
  regs = r;
  return 0;
}

kern_t bootstrap_look_up(name_t bp, const char* name, name_t* sp) {
  struct reg* r;
  struct right rt = {0, 0};
  int pid;
  unsigned gid;

  if (!bp)
    return MACH_SEND_INVALID_DEST;
  ipc_lock();
  r = find_reg(name);
  if (r && !r->right.port->dead) {
    rt.port = r->right.port;
    rt.type = 'S';
    rt.port->srights++;
    rt.port->refs++;
  } else if (net_init() == 0 && read_reg_file(name, &pid, &gid)) {
    struct wire_right w = {pid, gid, 1};

    rt = get_right(&w);
  }

  if (!rt.port) {
    ipc_unlock();
    return BOOTSTRAP_UNKNOWN_SERVICE;
  }
  *sp = copyout(rt);
  ipc_unlock();
  return 0;
}

kern_t bootstrap_look_up2(name_t bp, const char* name, name_t* sp, int pid, unsigned long long flags) {
  (void)pid;
  (void)flags;
  return bootstrap_look_up(bp, name, sp);
}

kern_t bootstrap_register(name_t bp, const char* name, name_t sp) {
  kern_t k;
  unsigned disp;

  if (!bp)
    return MACH_SEND_INVALID_DEST;
  ipc_lock();
  if (!sp) { /* unregister */
    struct reg** pp = &regs;

    while (*pp && strncmp((*pp)->name, name, sizeof(*pp)->name))
      pp = &(*pp)->next;
    if (!*pp) {
      ipc_unlock();
      return BOOTSTRAP_UNKNOWN_SERVICE;
    }
    drop_reg(pp);
    ipc_unlock();
    return 0;
  }

  if (name_taken(name)) {
    ipc_unlock();
    return BOOTSTRAP_NAME_IN_USE;
  }
  /* The name service gets a send right: made from a receive right, else a copy. */
  disp = check_copyin(sp, MAKE_SEND, 1) == 0 ? MAKE_SEND : COPY_SEND;
  if (check_copyin(sp, disp, 1)) {
    ipc_unlock();
    return KERN_INVALID_RIGHT;
  }
  k = add_reg(name, copyin(sp, disp), 0);
  ipc_unlock();
  return k;
}

kern_t bootstrap_register2(name_t bp, const char* name, name_t sp, unsigned long long flags) {
  (void)flags;
  return bootstrap_register(bp, name, sp);
}

kern_t bootstrap_check_in(name_t bp, const char* name, name_t* sp) {
  name_t n;
  kern_t k;

  if (!bp)
    return MACH_SEND_INVALID_DEST;
  ipc_lock();
  if (name_taken(name)) {
    /* a name of another process may not be checked in */
    k = find_reg(name) ? BOOTSTRAP_SERVICE_ACTIVE : BOOTSTRAP_NOT_PRIVILEGED;
    ipc_unlock();
    return k;
  }
  k = new_receive(0, &n);
  if (k == 0)
    k = add_reg(name, copyin(n, MAKE_SEND), 1);
  if (k == 0) {
    *sp = n;
  } else {
    struct entry* e = find(n);

    if (e)
      drop_receive(e);
  }
  ipc_unlock();
  return k;
}

kern_t bootstrap_check_in2(name_t bp, const char* name, name_t* sp, unsigned long long flags) {
  (void)flags;
  return bootstrap_check_in(bp, name, sp);
}

kern_t bootstrap_parent(name_t bp, name_t* parent) {
  *parent = bp;
  return 0;
}

extern const char* mach_error_string(int error);

const char* bootstrap_strerror(kern_t r) {
  switch (r) {
    case 0:
      return "Success";
    case 1100:
      return "Permission denied";
    case 1101:
      return "Service name already exists";
    case 1102:
      return "Unknown service name";
    case 1103:
      return "Service is already active";
    case 1104:
      return "Too many lookups were requested in one request";
    case 1105:
      return "Out of memory";
  }
  return r >= 1100 && r < 1200 ? "unknown error code" : mach_error_string(r);
}
