//--- mach-ipc-moved.c
/* A thread waits for a message on a port, and another one takes the receive right away: into a message, to the
   notify port of a port-destroyed request, or with mach_port_destroy. The wait must end. Compared with macOS 27
   (mach-ipc-moved.expected). */
#include <mach/mach.h>
#include <mach/notify.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

#define SELF mach_task_self()

typedef struct {
  mach_msg_header_t h;
  mach_msg_body_t b;
  mach_msg_port_descriptor_t d;
  char trailer[128];
} port_message;

static mach_port_t port;
static mach_msg_option_t options;
static int seconds;

static kern_return_t receive(mach_port_t p, port_message* m, mach_msg_option_t option, unsigned timeout) {
  memset(m, 0, sizeof *m);
  return mach_msg(&m->h, MACH_RCV_MSG | option, 0, sizeof *m, p, timeout, 0);
}

static void* wait_port(void* arg) {
  port_message m;
  struct timeval a, b;

  gettimeofday(&a, 0);
  *(kern_return_t*)arg = receive(port, &m, options, 10000);
  gettimeofday(&b, 0);
  seconds = (int)(b.tv_sec - a.tv_sec);
  return 0;
}

static mach_port_t both(void) {
  mach_port_t p = 0;

  mach_port_allocate(SELF, MACH_PORT_RIGHT_RECEIVE, &p);
  mach_port_insert_right(SELF, p, p, MACH_MSG_TYPE_MAKE_SEND);
  return p;
}

static kern_return_t move(mach_port_t p, mach_port_t to) {
  port_message m;

  memset(&m, 0, sizeof m);
  m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0) | MACH_MSGH_BITS_COMPLEX;
  m.h.msgh_size = sizeof m - sizeof m.trailer;
  m.h.msgh_remote_port = to;
  m.b.msgh_descriptor_count = 1;
  m.d.name = p;
  m.d.disposition = MACH_MSG_TYPE_MOVE_RECEIVE;
  m.d.type = MACH_MSG_PORT_DESCRIPTOR;
  return mach_msg(&m.h, MACH_SEND_MSG, m.h.msgh_size, 0, 0, 0, 0);
}

static void test(const char* what, int how, mach_msg_option_t option) {
  mach_port_t to = both(), old = 0;
  kern_return_t got = 0, r = 0;
  port_message m;
  pthread_t t;

  port = both();
  options = option;
  if (how == 1)
    mach_port_request_notification(SELF, port, MACH_NOTIFY_PORT_DESTROYED, 0, to, MACH_MSG_TYPE_MAKE_SEND_ONCE, &old);
  pthread_create(&t, 0, wait_port, &got);
  usleep(200000);
  if (how == 0)
    r = move(port, to);
  else if (how == 1)
    r = mach_port_mod_refs(SELF, port, MACH_PORT_RIGHT_RECEIVE, -1);
  else
    r = mach_port_destroy(SELF, port);
  if (how < 2 && r == 0) {
    r = receive(to, &m, MACH_RCV_TIMEOUT, 5000);
    if (r == 0 && m.d.name != port)
      r = -1;
  }
  pthread_join(t, 0);
  printf("%s: %#x, the wait ends with %#x %s\n", what, r, got, seconds >= 5 ? "at the timeout" : "at once");
}

int main(void) {
  test("moved", 0, MACH_RCV_TIMEOUT);
  test("moved, wait without a timeout", 0, 0);
  test("port-destroyed request", 1, MACH_RCV_TIMEOUT);
  test("destroyed", 2, MACH_RCV_TIMEOUT);
  return 0;
}
//--- mach-ipc-moved.expected
moved: 0, the wait ends with 0x10004006 at once
moved, wait without a timeout: 0, the wait ends with 0x10004006 at once
port-destroyed request: 0, the wait ends with 0x10004006 at once
destroyed: 0, the wait ends with 0x10004006 at once
