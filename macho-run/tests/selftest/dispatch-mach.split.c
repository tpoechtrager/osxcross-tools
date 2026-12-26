//--- dispatch-mach.c
/* Dispatch sources on Mach ports: DISPATCH_SOURCE_TYPE_MACH_RECV and DISPATCH_SOURCE_TYPE_MACH_SEND with
   DISPATCH_MACH_SEND_DEAD. The output is that of macOS 27 (dispatch-mach.expected).
   With TURNS=n in the environment, only the parts that need no other process run, n times. */
#include <dispatch/dispatch.h>
#include <mach/mach.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define NMANY 100

typedef struct {
  mach_msg_header_t h;
  int value;
} msg_t;

typedef struct {
  msg_t m;
  char trailer[128];
} rcv_t;

static int quiet;
#define P(...) (quiet ? 0 : printf(__VA_ARGS__))

static mach_port_t new_port(void) {
  mach_port_t p = 0;
  if (mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &p) ||
      mach_port_insert_right(mach_task_self(), p, p, MACH_MSG_TYPE_MAKE_SEND)) {
    printf("no port\n");
    exit(1);
  }
  return p;
}

static void free_port(mach_port_t p) {
  mach_port_mod_refs(mach_task_self(), p, MACH_PORT_RIGHT_RECEIVE, -1);
  mach_port_deallocate(mach_task_self(), p);
}

static kern_return_t send_value(mach_port_t p, int value) {
  msg_t m;
  memset(&m, 0, sizeof m);
  m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  m.h.msgh_size = sizeof m;
  m.h.msgh_remote_port = p;
  m.h.msgh_id = 100 + value;
  m.value = value;
  return mach_msg(&m.h, MACH_SEND_MSG, sizeof m, 0, 0, 0, 0);
}

/* The value of the next message, -1 without one. */
static int take(mach_port_t p) {
  rcv_t r;
  memset(&r, 0, sizeof r);
  if (mach_msg(&r.m.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof r, p, 0, 0))
    return -1;
  return r.m.value;
}

static int wait_sem(dispatch_semaphore_t s) {
  return dispatch_semaphore_wait(s, dispatch_time(DISPATCH_TIME_NOW, 20ull * NSEC_PER_SEC)) != 0;
}

/* Whether S stays 0 for a while. */
static int stays_quiet(dispatch_semaphore_t s) {
  return dispatch_semaphore_wait(s, dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_MSEC)) != 0;
}

static void cancel_and_wait(dispatch_source_t ds) {
  dispatch_semaphore_t done = dispatch_semaphore_create(0);
  dispatch_source_set_cancel_handler(ds, ^{
    dispatch_semaphore_signal(done);
  });
  dispatch_source_cancel(ds);
  if (wait_sem(done))
    printf("no cancel handler\n");
  dispatch_release(done);
}

static void queued_before(dispatch_queue_t q) {
  mach_port_t p = new_port();
  dispatch_semaphore_t s = dispatch_semaphore_create(0);
  dispatch_source_t ds = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, p, 0, q);
  __block int sum = 0, wrong = 0;
  __block unsigned long data = 99;

  send_value(p, 1);
  send_value(p, 2);
  send_value(p, 4);
  dispatch_source_set_event_handler(ds, ^{
    int v = take(p); /* one message at a time: the source is called again for the others */
    data = dispatch_source_get_data(ds);
    if (v < 0)
      wrong++;
    else
      sum += v;
    if (v >= 0)
      dispatch_semaphore_signal(s);
  });
  P("not resumed: quiet %d\n", stays_quiet(s));
  dispatch_resume(ds);
  int lost = wait_sem(s) + wait_sem(s) + wait_sem(s);
  P("queued before the resume: lost %d sum %d empty %d data %lu handle %d mask %lu\n", lost, sum, wrong, data,
    dispatch_source_get_handle(ds) == p, (unsigned long)dispatch_source_get_mask(ds));
  send_value(p, 8);
  lost = wait_sem(s);
  P("sent later: lost %d sum %d\n", lost, sum);

  dispatch_suspend(ds);
  send_value(p, 16);
  P("suspended: quiet %d\n", stays_quiet(s));
  dispatch_resume(ds);
  lost = wait_sem(s);
  P("resumed: lost %d sum %d\n", lost, sum);

  cancel_and_wait(ds);
  P("cancelled: %d\n", dispatch_source_testcancel(ds) != 0);
  send_value(p, 32);
  P("after the cancel: quiet %d, queued %d\n", stays_quiet(s), take(p));
  dispatch_release(ds);
  free_port(p);
  dispatch_release(s);
}

/* The event stays as long as the message is there. */
static void level(dispatch_queue_t q) {
  mach_port_t p = new_port();
  dispatch_semaphore_t s = dispatch_semaphore_create(0);
  dispatch_source_t ds = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, p, 0, q);
  __block int calls = 0, value = 0;

  dispatch_source_set_event_handler(ds, ^{
    if (++calls < 4)
      return;
    value = take(p);
    dispatch_semaphore_signal(s);
  });
  dispatch_resume(ds);
  send_value(p, 7);
  int lost = wait_sem(s);
  P("level: lost %d calls %d value %d\n", lost, calls, value);
  cancel_and_wait(ds);
  dispatch_release(ds);
  free_port(p);
  dispatch_release(s);
}

/* The port goes away while the source is active, and its name comes back for another port. */
static void destroyed(dispatch_queue_t q) {
  mach_port_t p = new_port();
  dispatch_semaphore_t s = dispatch_semaphore_create(0);
  dispatch_source_t ds = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, p, 0, q);

  dispatch_source_set_event_handler(ds, ^{
    dispatch_semaphore_signal(s);
  });
  dispatch_resume(ds);
  dispatch_sync(q, ^{
  });
  usleep(20000);
  free_port(p);
  P("port destroyed: quiet %d\n", stays_quiet(s));

  kern_return_t r = mach_port_allocate_name(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, p);
  mach_port_insert_right(mach_task_self(), p, p, MACH_MSG_TYPE_MAKE_SEND);
  send_value(p, 3);
  P("name again: %d, old source quiet %d\n", r, stays_quiet(s));

  __block int value = 0;
  dispatch_semaphore_t s2 = dispatch_semaphore_create(0);
  dispatch_source_t ds2 = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, p, 0, q);
  dispatch_source_set_event_handler(ds2, ^{
    value = take(p);
    dispatch_semaphore_signal(s2);
  });
  dispatch_resume(ds2);
  int lost = wait_sem(s2);
  P("new source: lost %d value %d\n", lost, value);
  cancel_and_wait(ds);
  dispatch_release(ds);
  send_value(p, 5);
  lost = wait_sem(s2);
  P("old source cancelled: lost %d value %d\n", lost, value);
  cancel_and_wait(ds2);
  dispatch_release(ds2);
  free_port(p);
  dispatch_release(s);
  dispatch_release(s2);
}

struct sender {
  mach_port_t* ports;
  int from;
};

static void* sender_main(void* arg) {
  struct sender* s = arg;
  for (int i = 0; i < 20; i++)
    for (int j = 0; j < NMANY; j++)
      send_value(s->ports[(j + s->from) % NMANY], 1);
  return 0;
}

static void many(void) {
  static mach_port_t ports[NMANY];
  static dispatch_source_t ds[NMANY];
  static atomic_int sum;
  dispatch_queue_t c = dispatch_queue_create("many", DISPATCH_QUEUE_CONCURRENT);
  dispatch_semaphore_t s = dispatch_semaphore_create(0);

  sum = 0;
  for (int i = 0; i < NMANY; i++) {
    mach_port_t p = ports[i] = new_port();
    ds[i] = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, p, 0, c);
    dispatch_source_set_event_handler(ds[i], ^{
      int v;
      while ((v = take(p)) >= 0)
        if (atomic_fetch_add(&sum, v) + v == 4 * 20 * NMANY)
          dispatch_semaphore_signal(s);
    });
    dispatch_resume(ds[i]);
  }
  pthread_t t[4];
  struct sender a[4];
  for (int i = 0; i < 4; i++) {
    a[i] = (struct sender){ports, i * 25};
    pthread_create(&t[i], 0, sender_main, &a[i]);
  }
  for (int i = 0; i < 4; i++)
    pthread_join(t[i], 0);
  int lost = wait_sem(s);
  P("%d ports, 4 threads: lost %d sum %d\n", NMANY, lost, (int)sum);
  for (int i = 0; i < NMANY; i++) {
    cancel_and_wait(ds[i]);
    dispatch_release(ds[i]);
    free_port(ports[i]);
  }
  dispatch_release(s);
  dispatch_release(c);
}

/* A send right SEND to a new port, under a name of its own: the receive right moves into a message. */
static unsigned dead_refs(mach_port_t p) {
  mach_port_urefs_t n = 0;
  mach_port_get_refs(mach_task_self(), p, MACH_PORT_RIGHT_DEAD_NAME, &n);
  return n;
}

static dispatch_source_t send_source(mach_port_t p, dispatch_queue_t q, dispatch_semaphore_t s, unsigned long* data) {
  dispatch_source_t ds = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_SEND, p, DISPATCH_MACH_SEND_DEAD, q);
  dispatch_source_set_event_handler(ds, ^{
    *data = dispatch_source_get_data(ds);
    dispatch_semaphore_signal(s);
  });
  dispatch_resume(ds);
  return ds;
}

static void send_dead(dispatch_queue_t q) {
  mach_port_t p = new_port();
  dispatch_semaphore_t s = dispatch_semaphore_create(0);
  static unsigned long d1, d2;

  d1 = d2 = 0;
  dispatch_source_t a = send_source(p, q, s, &d1), b = send_source(p, q, s, &d2);
  send_value(p, 1);
  P("send source: quiet %d mask %lu\n", stays_quiet(s), (unsigned long)dispatch_source_get_mask(a));
  mach_port_mod_refs(mach_task_self(), p, MACH_PORT_RIGHT_RECEIVE, -1);
  int lost = wait_sem(s) + wait_sem(s);
  P("dead: lost %d data %lu %lu, once %d, dead name references %u\n", lost, d1, d2, stays_quiet(s), dead_refs(p));
  cancel_and_wait(a);
  cancel_and_wait(b);
  dispatch_release(a);
  dispatch_release(b);

  d1 = 0;
  a = send_source(p, q, s, &d1);
  lost = wait_sem(s);
  P("dead before the source: event %d data %lu, dead name references %u\n", !lost, d1, dead_refs(p));
  cancel_and_wait(a);
  dispatch_release(a);
  /* A new source right after the cancellation of the previous one, often at its address. */
  lost = 0;
  for (int i = 0; i < 2000 && !lost; i++) {
    a = send_source(p, q, s, &d1);
    lost = wait_sem(s);
    dispatch_source_cancel(a);
    dispatch_release(a);
  }
  P("one after the other: lost %d\n", lost);
  mach_port_deallocate(mach_task_self(), p);

  p = new_port();
  a = send_source(p, q, s, &d1);
  stays_quiet(s);
  mach_port_deallocate(mach_task_self(), p);
  P("send right released: quiet %d\n", stays_quiet(s));
  mach_port_mod_refs(mach_task_self(), p, MACH_PORT_RIGHT_RECEIVE, -1);
  P("then the receive right: quiet %d\n", stays_quiet(s));
  cancel_and_wait(a);
  dispatch_release(a);
  dispatch_release(s);
}

static void port_set(dispatch_queue_t q) {
  mach_port_t set, p[2] = {new_port(), new_port()};
  dispatch_semaphore_t s = dispatch_semaphore_create(0);
  __block int sum = 0;

  mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_PORT_SET, &set);
  mach_port_insert_member(mach_task_self(), p[0], set);
  dispatch_source_t ds = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, set, 0, q);
  dispatch_source_set_event_handler(ds, ^{
    int v = take(set);
    if (v >= 0) {
      sum += v;
      dispatch_semaphore_signal(s);
    }
  });
  dispatch_resume(ds);
  send_value(p[0], 1);
  send_value(p[1], 2);
  int lost = wait_sem(s);
  P("port set: lost %d sum %d\n", lost, sum);
  mach_port_insert_member(mach_task_self(), p[1], set);
  lost = wait_sem(s);
  P("port added: lost %d sum %d\n", lost, sum);
  cancel_and_wait(ds);
  dispatch_release(ds);
  mach_port_mod_refs(mach_task_self(), set, MACH_PORT_RIGHT_PORT_SET, -1);
  free_port(p[0]);
  free_port(p[1]);
  dispatch_release(s);
}

static void bad_arguments(dispatch_queue_t q) {
  dispatch_semaphore_t s = dispatch_semaphore_create(0);
  dispatch_source_t ds;

  P("receive source of port 0: %d, with a mask: %d\n",
    dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, 0, 0, q) != 0,
    dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, 0x5503, 1, q) != 0);
  P("send source with an unknown mask: %d\n",
    dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_SEND, 0x5503, 0x100, q) != 0);
  ds = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, 0x5503, 0, q);
  dispatch_source_set_event_handler(ds, ^{
    dispatch_semaphore_signal(s);
  });
  dispatch_resume(ds);
  P("receive source of a name that is no port: quiet %d\n", stays_quiet(s));
  cancel_and_wait(ds);
  dispatch_release(ds);
  dispatch_release(s);
}

/* The child of a process that has not used dispatch yet makes a source of its own. */
static void in_child(void) {
  fflush(stdout);
  pid_t pid = fork();
  if (!pid) {
    dispatch_queue_t q = dispatch_queue_create("child", 0);
    mach_port_t p = new_port();
    dispatch_semaphore_t s = dispatch_semaphore_create(0);
    dispatch_source_t ds = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, p, 0, q);
    __block int value = 0;
    dispatch_source_set_event_handler(ds, ^{
      value = take(p);
      dispatch_semaphore_signal(s);
    });
    dispatch_resume(ds);
    send_value(p, 9);
    _exit(wait_sem(s) ? 1 : 40 + value);
  }
  int st = 0;
  waitpid(pid, &st, 0);
  P("source in a child: exit %d signal %d\n", WEXITSTATUS(st), WTERMSIG(st));
}

int main(void) {
  const char* env = getenv("TURNS");
  int turns = env ? atoi(env) : 1;
  setvbuf(stdout, 0, _IOLBF, 0);
  if (!env)
    in_child();
  dispatch_queue_t q = dispatch_queue_create("test", 0);
  for (int i = 0; i < turns; i++) {
    quiet = env != 0;
    queued_before(q);
    level(q);
    many();
    destroyed(q);
    send_dead(q);
    port_set(q);
    bad_arguments(q);
  }
  printf("done\n");
  return 0;
}
//--- dispatch-mach.expected
source in a child: exit 49 signal 0
not resumed: quiet 1
queued before the resume: lost 0 sum 7 empty 0 data 2 handle 1 mask 0
sent later: lost 0 sum 15
suspended: quiet 1
resumed: lost 0 sum 31
cancelled: 1
after the cancel: quiet 1, queued 32
level: lost 0 calls 4 value 7
100 ports, 4 threads: lost 0 sum 8000
port destroyed: quiet 1
name again: 0, old source quiet 1
new source: lost 0 value 3
old source cancelled: lost 0 value 5
send source: quiet 1 mask 1
dead: lost 0 data 1 1, once 1, dead name references 1
dead before the source: event 1 data 1, dead name references 1
one after the other: lost 0
send right released: quiet 1
then the receive right: quiet 1
port set: lost 0 sum 1
port added: lost 0 sum 3
receive source of port 0: 0, with a mask: 0
send source with an unknown mask: 0
receive source of a name that is no port: quiet 1
done
