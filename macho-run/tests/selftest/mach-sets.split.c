//--- mach-sets.c
/* A Mach port in several port sets, the timer ports of the kernel (mk_timer_create and so on, which the SDK headers do
   not declare), and threads that wait for messages while the process also talks to others. The output is that of
   macOS 27 (mach-sets.expected). */
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#define P(fmt, ...) printf(fmt "\n", ##__VA_ARGS__)

extern mach_port_t bootstrap_port;
kern_return_t bootstrap_look_up(mach_port_t bp, const char* name, mach_port_t* sp);
kern_return_t bootstrap_check_in(mach_port_t bp, const char* name, mach_port_t* sp);

typedef struct {
  mach_msg_header_t h;
  char rest[256];
} rcv_t;

static mach_port_t task;

static mach_port_t new_port(int right) {
  mach_port_t p = 0;
  if (mach_port_allocate(task, right, &p))
    exit(1);
  if (right == MACH_PORT_RIGHT_RECEIVE)
    mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND);
  return p;
}

static void send_id(mach_port_t p, int id) {
  mach_msg_header_t h;
  memset(&h, 0, sizeof h);
  h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  h.msgh_size = sizeof h;
  h.msgh_remote_port = p;
  h.msgh_id = id;
  if (mach_msg(&h, MACH_SEND_MSG, sizeof h, 0, 0, 0, 0))
    P("send %d failed", id);
}

/* The id of the next message, or the error. */
static int take(mach_port_t p, unsigned ms) {
  rcv_t r;
  kern_return_t k = mach_msg(&r.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof r, p, ms, 0);
  return k ? (int)k : r.h.msgh_id;
}

static int in_set(mach_port_t set, mach_port_t p) {
  mach_port_name_array_t m = 0;
  mach_msg_type_number_t n = 0;
  int found = 0;
  if (mach_port_get_set_status(task, set, &m, &n))
    return -1;
  for (unsigned i = 0; i < n; i++)
    found += m[i] == p;
  vm_deallocate(task, (vm_address_t)m, n * sizeof *m);
  return found;
}

static void sets(void) {
  enum { N = 40 };
  mach_port_t p = new_port(MACH_PORT_RIGHT_RECEIVE), q = new_port(MACH_PORT_RIGHT_RECEIVE), s[N];
  int i, sum = 0;

  for (i = 0; i < N; i++) {
    s[i] = new_port(MACH_PORT_RIGHT_PORT_SET);
    sum += mach_port_insert_member(task, p, s[i]) == 0;
  }
  P("inserted into %d sets, again %#x", sum, mach_port_insert_member(task, p, s[3]));
  for (i = sum = 0; i < N; i++)
    sum += in_set(s[i], p) == 1;
  P("member of %d sets", sum);
  for (i = sum = 0; i < N; i++) {
    send_id(p, i);
    sum += take(s[i], 1000) == i;
  }
  P("received from %d sets", sum);
  send_id(p, 5);
  P("one message: %d, then %#x", take(s[7], 0), take(s[8], 0));
  P("extract %#x, again %#x", mach_port_extract_member(task, p, s[1]), mach_port_extract_member(task, p, s[1]));
  P("in the set %d, in another one %d", in_set(s[1], p), in_set(s[2], p));
  send_id(p, 6);
  P("extracted %#x, other %d", take(s[1], 0), take(s[2], 0));
  P("destroy a set %#x", mach_port_mod_refs(task, s[4], MACH_PORT_RIGHT_PORT_SET, -1));
  mach_port_insert_member(task, q, s[0]);
  P("move %#x", mach_port_move_member(task, p, s[0]));
  for (i = sum = 0; i < N; i++)
    sum += i != 4 && in_set(s[i], p) == 1;
  P("member of %d set, other member %d", sum, in_set(s[0], q));
  mach_port_insert_member(task, p, s[9]);
  P("move out %#x", mach_port_move_member(task, p, 0));
  P("member %d %d", in_set(s[0], p), in_set(s[9], p));
  mach_port_insert_member(task, p, s[0]);
  mach_port_insert_member(task, p, s[9]);
  mach_port_mod_refs(task, p, MACH_PORT_RIGHT_RECEIVE, -1);
  P("port died: member %d %d", in_set(s[0], p), in_set(s[9], p));
  for (i = 0; i < N; i++)
    if (i != 4)
      mach_port_mod_refs(task, s[i], MACH_PORT_RIGHT_PORT_SET, -1);
  mach_port_mod_refs(task, q, MACH_PORT_RIGHT_RECEIVE, -1);
}

static uint64_t ticks_ms(uint64_t ms) {
  mach_timebase_info_data_t tb;
  mach_timebase_info(&tb);
  return ms * 1000000 * tb.denom / tb.numer;
}

/* <mach/mk_timer.h> of xnu */
extern mach_port_t mk_timer_create(void);
extern kern_return_t mk_timer_destroy(mach_port_t name);
extern kern_return_t mk_timer_arm(mach_port_t name, uint64_t expire_time);
extern kern_return_t mk_timer_cancel(mach_port_t name, uint64_t* result_time);

static void* arm_later(void* t) {
  usleep(30000);
  mk_timer_arm((mach_port_t)(uintptr_t)t, mach_absolute_time() + ticks_ms(20));
  return 0;
}

static void timers(void) {
  mach_port_t t = mk_timer_create(), t2 = mk_timer_create();
  mach_port_t s = new_port(MACH_PORT_RIGHT_PORT_SET), p = new_port(MACH_PORT_RIGHT_RECEIVE);
  mach_port_type_t type = 0;
  rcv_t r;

  mach_port_type(task, t, &type);
  P("timer: type %#x", type & 0x1f0000);
  uint64_t start = mach_absolute_time(), old = 1;
  P("arm %#x", mk_timer_arm(t, start + ticks_ms(50)));
  P("early: %#x", take(t, 1));
  kern_return_t k = mach_msg(&r.h, MACH_RCV_MSG, 0, sizeof r, t, 0, 0);
  uint64_t took = mach_absolute_time() - start;
  P("fired: %#x id %d size %d from the timer %d in time %d", k, r.h.msgh_id, (int)r.h.msgh_size,
    r.h.msgh_local_port == t, took >= ticks_ms(50) && took < ticks_ms(1000));
  P("once: %#x", take(t, 70));
  P("cancel when idle: %#x time %d", mk_timer_cancel(t, &old), old != 0);
  mk_timer_arm(t, start = mach_absolute_time() + ticks_ms(40));
  P("cancel: %#x time %d", mk_timer_cancel(t, &old), old >= start);
  P("cancelled: %#x", take(t, 70));
  mk_timer_arm(t, mach_absolute_time() + ticks_ms(60000));
  mk_timer_arm(t, mach_absolute_time() + ticks_ms(10));
  P("armed again: %d", take(t, 20000));
  mk_timer_arm(t, 1);
  P("time in the past: %d", take(t, 20000));

  mach_port_insert_member(task, t, s);
  mach_port_insert_member(task, t2, s);
  mach_port_insert_member(task, p, s);
  mk_timer_arm(t2, mach_absolute_time() + ticks_ms(20));
  mk_timer_arm(t, mach_absolute_time() + ticks_ms(60));
  int right = 1;
  for (int i = 0; i < 2; i++) {
    k = mach_msg(&r.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof r, s, 20000, 0);
    right &= !k && r.h.msgh_local_port == (i ? t : t2);
  }
  P("in a set, in order: %d", right);
  pthread_t th;
  pthread_create(&th, 0, arm_later, (void*)(uintptr_t)t);
  k = mach_msg(&r.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof r, s, 20000, 0);
  P("armed by a thread: %#x %d", k, r.h.msgh_local_port == t);
  pthread_join(th, 0);
  P("arm another port: %d", mk_timer_arm(p, 1) != 0);
  P("destroy: %#x", mk_timer_destroy(t));
  P("again: %d", mk_timer_destroy(t) != 0);
  mk_timer_destroy(t2);
  mach_port_mod_refs(task, s, MACH_PORT_RIGHT_PORT_SET, -1);
  mach_port_mod_refs(task, p, MACH_PORT_RIGHT_RECEIVE, -1);
}

/* The bootstrap functions connect the process to the others of the run while threads already wait. */
#define NTHREADS 6
static mach_port_t ports[NTHREADS], done;

static void* ponger(void* arg) {
  int i = (int)(intptr_t)arg, n;
  while ((n = take(ports[i], 20000)) > 0)
    send_id(done, n + 1);
  return 0;
}

static void waits(void) {
  pthread_t t[NTHREADS];
  mach_port_t none = 0;
  struct rusage a, b;
  int i, j, good = 0;

  done = new_port(MACH_PORT_RIGHT_RECEIVE);
  for (i = 0; i < NTHREADS; i++) {
    ports[i] = new_port(MACH_PORT_RIGHT_RECEIVE);
    pthread_create(&t[i], 0, ponger, (void*)(intptr_t)i);
  }
  usleep(20000);
  P("unknown name: %d", bootstrap_look_up(bootstrap_port, "at.test.mach-sets.none", &none) != 0);
  for (i = 0; i < 500; i++)
    for (j = 0; j < NTHREADS; j++) {
      send_id(ports[j], 10 * i + j + 1);
      good += take(done, 20000) == 10 * i + j + 2;
    }
  P("answers: %d", good);
  getrusage(RUSAGE_SELF, &a);
  usleep(1000000);
  getrusage(RUSAGE_SELF, &b);
  long us = (b.ru_utime.tv_sec - a.ru_utime.tv_sec + b.ru_stime.tv_sec - a.ru_stime.tv_sec) * 1000000L +
            b.ru_utime.tv_usec - a.ru_utime.tv_usec + b.ru_stime.tv_usec - a.ru_stime.tv_usec;
  long switches = b.ru_nvcsw - a.ru_nvcsw;
  /* GREEN: green threads take turns, so a thread that waits for a socket wakes up often. */
  int idle = us < 200000 && (switches < 50 || getenv("GREEN"));
  P("idle: %d", idle);
  if (!idle)
    fprintf(stderr, "%d waiting threads used %ld us of CPU time in 1 s and slept %ld times\n", NTHREADS, us, switches);
  for (i = 0; i < NTHREADS; i++)
    send_id(ports[i], 0);
  for (i = 0; i < NTHREADS; i++) {
    pthread_join(t[i], 0);
    mach_port_mod_refs(task, ports[i], MACH_PORT_RIGHT_RECEIVE, -1);
  }
}

/* A child that was forked before either process has used a Mach port finds a port of its parent by its name. */
static void fork_first(void) {
  int gate[2], st = 0;
  char c, name[64];
  mach_port_t p = 0;

  if (pipe(gate))
    exit(1);
  pid_t pid = fork();
  if (!pid) {
    close(gate[1]);
    if (read(gate[0], &c, 1) != 1)
      _exit(1);
    snprintf(name, sizeof name, "at.test.mach-sets.%d", (int)getppid());
    if (bootstrap_look_up(bootstrap_port, name, &p))
      _exit(2);
    send_id(p, 7);
    _exit(0);
  }
  snprintf(name, sizeof name, "at.test.mach-sets.%d", (int)getpid());
  int r = bootstrap_check_in(bootstrap_port, name, &p);
  if (write(gate[1], "x", 1) != 1)
    exit(1);
  waitpid(pid, &st, 0);
  P("forked first: check in %d, child %d, message %d", r, WEXITSTATUS(st), take(p, 20000));
}

int main(void) {
  task = mach_task_self();
  setvbuf(stdout, 0, _IOLBF, 0);
  fork_first();
  sets();
  timers();
  waits();
  return 0;
}
//--- mach-sets.expected
forked first: check in 0, child 0, message 7
inserted into 40 sets, again 0xb
member of 40 sets
received from 40 sets
one message: 5, then 0x10004003
extract 0, again 0xc
in the set 0, in another one 1
extracted 0x10004003, other 6
destroy a set 0
move 0
member of 1 set, other member 1
move out 0
member 0 0
port died: member 0 0
timer: type 0x20000
arm 0
early: 0x10004003
fired: 0 id 0 size 48 from the timer 1 in time 1
once: 0x10004003
cancel when idle: 0 time 0
cancel: 0 time 1
cancelled: 0x10004003
armed again: 0
time in the past: 0
in a set, in order: 1
armed by a thread: 0 1
arm another port: 1
destroy: 0
again: 1
unknown name: 1
answers: 3000
idle: 1
