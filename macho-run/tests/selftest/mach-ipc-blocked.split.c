//--- mach-ipc-blocked.c
/* Messages between processes when a thread does not wait the usual way. First, a signal handler leaves mach_msg with
   siglongjmp or pthread_exit: another wait must still get the messages of other processes. Then a port dies whose
   messages have reply rights of a process that does not read. Last, two processes send each other many messages
   before either receives one: send-once rights ignore the queue limit, so neither may block. The output is compared
   with what macOS 27 prints (mach-ipc-blocked.expected). */
#include <errno.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <mach/notify.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

extern mach_port_t bootstrap_port;
kern_return_t bootstrap_look_up(mach_port_t bp, const char* name, mach_port_t* sp);
kern_return_t bootstrap_check_in(mach_port_t bp, const char* name, mach_port_t* sp);

#define SELF mach_task_self()
#define COUNT 100

typedef struct {
  mach_msg_header_t h;
  int value;
  char trailer[128];
} message;

typedef struct {
  mach_msg_header_t h;
  mach_msg_body_t b;
  mach_msg_ool_ports_descriptor_t d;
  char trailer[128];
} rights_message;

static sigjmp_buf left;
static mach_port_t quiet;

static void leave(int sig) {
  (void)sig;
  siglongjmp(left, 1);
}

static void end_thread(int sig) {
  (void)sig;
  pthread_exit(0);
}

static kern_return_t receive(mach_port_t p, message* m, unsigned timeout) {
  memset(m, 0, sizeof *m);
  return mach_msg(&m->h, MACH_RCV_MSG | (timeout ? MACH_RCV_TIMEOUT : 0), 0, sizeof *m, p, timeout, 0);
}

static void* wait_quiet(void* arg) {
  message m;

  (void)arg;
  receive(quiet, &m, 0);
  return 0;
}

static mach_port_t receive_right(void) {
  mach_port_t p = 0;

  mach_port_allocate(SELF, MACH_PORT_RIGHT_RECEIVE, &p);
  return p;
}

static mach_port_t look_up(const char* name) {
  mach_port_t p = 0;

  while (bootstrap_look_up(bootstrap_port, name, &p) != 0)
    usleep(10000);
  return p;
}

/* A child sends VALUE to NAME while this process waits. */
static void round_trip(const char* what, const char* name, mach_port_t port, int value) {
  message m;
  struct timeval a, b;
  kern_return_t r;
  int st;
  pid_t pid = fork();

  if (pid == 0) {
    memset(&m, 0, sizeof m);
    m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    m.h.msgh_remote_port = look_up(name);
    m.h.msgh_size = 28;
    m.value = value;
    usleep(300000);
    _exit(mach_msg(&m.h, MACH_SEND_MSG, 28, 0, 0, 0, 0) != 0);
  }
  gettimeofday(&a, 0);
  r = receive(port, &m, 20000);
  gettimeofday(&b, 0);
  waitpid(pid, &st, 0);
  printf("%s: %#x value %d, %s\n", what, r, m.value, b.tv_sec - a.tv_sec >= 15 ? "at the timeout" : "in time");
}

/* Exchanges COUNT send-once rights with the other process and uses them all, then receives. */
static int flood(const char* own_name, const char* other_name) {
  mach_port_t own, in = receive_right(), out[COUNT];
  rights_message r;
  int i;

  if (bootstrap_check_in(bootstrap_port, own_name, &own) != 0)
    return 1;
  for (i = 0; i < COUNT; i++)
    out[i] = in;
  memset(&r, 0, sizeof r);
  r.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0) | MACH_MSGH_BITS_COMPLEX;
  r.h.msgh_size = sizeof r - sizeof r.trailer;
  r.h.msgh_remote_port = look_up(other_name);
  r.b.msgh_descriptor_count = 1;
  r.d.address = out;
  r.d.count = COUNT;
  r.d.disposition = MACH_MSG_TYPE_MAKE_SEND_ONCE;
  r.d.type = MACH_MSG_OOL_PORTS_DESCRIPTOR;
  if (mach_msg(&r.h, MACH_SEND_MSG, r.h.msgh_size, 0, 0, 0, 0) != 0)
    return 2;
  if (mach_msg(&r.h, MACH_RCV_MSG, 0, sizeof r, own, 0, 0) != 0 || r.d.count != COUNT)
    return 3;
  memcpy(out, r.d.address, sizeof out);

  for (i = 0; i < COUNT; i++) {
    message m;

    memset(&m, 0, sizeof m);
    m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
    m.h.msgh_size = 28;
    m.h.msgh_remote_port = out[i];
    m.value = i;
    if (mach_msg(&m.h, MACH_SEND_MSG, 28, 0, 0, 0, 0) != 0)
      return 4;
  }
  for (i = 0; i < COUNT; i++) {
    message m;

    if (receive(in, &m, 0) != 0 || m.value != i)
      return 5;
  }
  return 0;
}

/* The port dies while messages wait in it whose reply rights belong to a process that does not read. Its name must
   be gone at once, also for a thread that looks at it meanwhile. */
static mach_port_t dying;
static volatile int stop, seen;

static void* look(void* arg) {
  mach_port_type_t t;

  (void)arg;
  while (!stop) {
    if (mach_port_type(SELF, dying, &t) == 0 && (t & MACH_PORT_TYPE_DEAD_NAME))
      seen = 1;
    usleep(100);
  }
  return 0;
}

static void die_with_messages(const char* name) {
  message m;
  pthread_t t;
  int i, st, sent[2];
  pid_t pid;
  char c;

  if (bootstrap_check_in(bootstrap_port, name, &dying) != 0 || pipe(sent) != 0)
    return;
  mach_port_set_attributes(SELF, dying, MACH_PORT_LIMITS_INFO, (mach_port_info_t) & (mach_port_limits_t){COUNT},
                           MACH_PORT_LIMITS_INFO_COUNT);
  pid = fork();
  if (pid == 0) {
    mach_port_t s = look_up(name), in = receive_right();

    for (i = 0; i < COUNT; i++) {
      memset(&m, 0, sizeof m);
      m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
      m.h.msgh_size = 28;
      m.h.msgh_remote_port = s;
      m.h.msgh_local_port = in;
      if (mach_msg(&m.h, MACH_SEND_MSG, 28, 0, 0, 0, 0) != 0)
        _exit(1);
    }
    write(sent[1], "", 1);
    usleep(800000);
    for (i = 0; i < COUNT; i++)
      if (receive(in, &m, 10000) != 0 || m.h.msgh_id != MACH_NOTIFY_SEND_ONCE)
        _exit(2);
    _exit(0);
  }
  close(sent[1]);
  /* Wait in mach_msg until the child has sent all: under macho-run a send can block until the receiver is in it. */
  fcntl(sent[0], F_SETFL, O_NONBLOCK);
  while (read(sent[0], &c, 1) < 0 && errno == EAGAIN)
    receive(quiet, &m, 10);
  close(sent[0]);
  receive(quiet, &m, 400);
  pthread_create(&t, 0, look, 0);
  mach_port_mod_refs(SELF, dying, MACH_PORT_RIGHT_RECEIVE, -1);
  stop = 1;
  pthread_join(t, 0);
  waitpid(pid, &st, 0);
  printf("port with waiting messages: child %d, dead name %d\n", st, seen);
}

int main(void) {
  char name[64], other[64];
  mach_port_t port;
  pthread_t t;
  struct itimerval timer = {{0, 0}, {0, 100000}};
  message m;
  volatile int i;
  int st = -1, r;
  pid_t pid;

  setvbuf(stdout, 0, _IONBF, 0);
  snprintf(name, sizeof name, "macho-run.blocked.%d", (int)getpid());
  snprintf(other, sizeof other, "%s.other", name);
  if (bootstrap_check_in(bootstrap_port, name, &port) != 0)
    return 1;
  quiet = receive_right();
  signal(SIGALRM, leave);
  signal(SIGUSR1, end_thread);

  round_trip("first message", name, port, 1);
  if (sigsetjmp(left, 1) == 0) {
    setitimer(ITIMER_REAL, &timer, 0);
    receive(quiet, &m, 0);
  }
  /* The same at different points of mach_msg: the signal may find the thread at work, not only asleep. */
  for (i = 0; i < 300; i++)
    if (sigsetjmp(left, 1) == 0) {
      timer.it_value.tv_usec = 50 + 7 * i;
      setitimer(ITIMER_REAL, &timer, 0);
      receive(quiet, &m, 0);
    }
  round_trip("after siglongjmp", name, port, 2);
  pthread_create(&t, 0, wait_quiet, 0);
  usleep(200000);
  pthread_kill(t, SIGUSR1);
  pthread_join(t, 0);
  round_trip("after pthread_exit", name, port, 3);

  snprintf(name, sizeof name, "%s.dying", other);
  die_with_messages(name);
  snprintf(name, sizeof name, "%s.first", other);
  pid = fork();
  signal(SIGALRM, SIG_DFL);
  alarm(40);
  if (pid == 0)
    _exit(flood(other, name));
  r = flood(name, other);
  waitpid(pid, &st, 0);
  printf("both send first: %d %d\n", r, st);
  return 0;
}
//--- mach-ipc-blocked.expected
first message: 0 value 1, in time
after siglongjmp: 0 value 2, in time
after pthread_exit: 0 value 3, in time
port with waiting messages: child 0, dead name 0
both send first: 0 0
