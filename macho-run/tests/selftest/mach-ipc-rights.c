/* mach_msg with a right that the message names more than once: the header takes its rights first, then the descriptors
   in their order, and a move leaves nothing for what comes after it. When a descriptor fails, the rights taken before it
   are gone. A message that carries the receive right of its own destination is destroyed. The output is compared with
   what macOS 27 prints (mach-ipc-rights.expected). */
#include <mach/mach.h>
#include <stdio.h>
#include <string.h>

#define SELF mach_task_self()
#define COPY MACH_MSG_TYPE_COPY_SEND
#define MOVE MACH_MSG_TYPE_MOVE_SEND
#define MAKE MACH_MSG_TYPE_MAKE_SEND
#define MOVE_ONCE MACH_MSG_TYPE_MOVE_SEND_ONCE
#define MAKE_ONCE MACH_MSG_TYPE_MAKE_SEND_ONCE
#define MOVE_RECEIVE MACH_MSG_TYPE_MOVE_RECEIVE

typedef struct {
  mach_msg_header_t h;
  mach_msg_body_t b;
  mach_msg_port_descriptor_t d[2];
  char trailer[128];
} message;

typedef struct {
  mach_msg_header_t h;
  mach_msg_body_t b;
  mach_msg_ool_ports_descriptor_t d;
} array_message;

static message m;

static void refs(const char* what, mach_port_t p) {
  mach_port_urefs_t s = 0, r = 0, o = 0, d = 0;

  mach_port_get_refs(SELF, p, MACH_PORT_RIGHT_SEND, &s);
  mach_port_get_refs(SELF, p, MACH_PORT_RIGHT_RECEIVE, &r);
  mach_port_get_refs(SELF, p, MACH_PORT_RIGHT_SEND_ONCE, &o);
  mach_port_get_refs(SELF, p, MACH_PORT_RIGHT_DEAD_NAME, &d);
  printf("  %s: send %u receive %u once %u dead %u\n", what, s, r, o, d);
}

static mach_port_t receive_right(void) {
  mach_port_t p = 0;

  mach_port_allocate(SELF, MACH_PORT_RIGHT_RECEIVE, &p);
  return p;
}

/* A receive right and one reference of a send right. */
static mach_port_t both(void) {
  mach_port_t p = receive_right();

  mach_port_insert_right(SELF, p, p, MAKE);
  return p;
}

static mach_port_t once(mach_port_t p) {
  mach_port_t n = 0;
  mach_msg_type_name_t t;

  mach_port_extract_right(SELF, p, MAKE_ONCE, &n, &t);
  return n;
}

static void descriptor(int i, mach_port_t p, int disp) {
  m.d[i].name = p;
  m.d[i].disposition = disp;
  m.d[i].type = MACH_MSG_PORT_DESCRIPTOR;
}

static void send(const char* what, mach_port_t dest, int ddisp, mach_port_t reply, int rdisp, int n) {
  m.h.msgh_bits = MACH_MSGH_BITS(ddisp, rdisp) | (n ? MACH_MSGH_BITS_COMPLEX : 0);
  m.h.msgh_size = n ? sizeof m.h + sizeof m.b + n * sizeof m.d[0] : sizeof m.h;
  m.h.msgh_remote_port = dest;
  m.h.msgh_local_port = reply;
  m.h.msgh_id = 7;
  m.b.msgh_descriptor_count = n;
  printf("%s: %#x\n", what, mach_msg(&m.h, MACH_SEND_MSG | MACH_SEND_TIMEOUT, m.h.msgh_size, 0, 0, 0, 0));
}

static void receive(mach_port_t p) {
  message r;
  kern_return_t k;
  unsigned i;

  memset(&r, 0, sizeof r);
  k = mach_msg(&r.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof r, p, 0, 0);
  printf("  receive: %#x", k);
  if (k == 0) {
    printf(" bits %#x reply %d", r.h.msgh_bits, r.h.msgh_remote_port != 0);
    if (r.h.msgh_bits & MACH_MSGH_BITS_COMPLEX)
      for (i = 0; i < r.b.msgh_descriptor_count; i++)
        printf(" %d", r.d[i].disposition);
  }
  printf("\n");
}

static void send_array(void) {
  mach_port_t a = both(), b = both(), names[3] = {b, 0, b};
  array_message s;

  memset(&s, 0, sizeof s);
  s.h.msgh_bits = MACH_MSGH_BITS(COPY, 0) | MACH_MSGH_BITS_COMPLEX;
  s.h.msgh_size = sizeof s;
  s.h.msgh_remote_port = a;
  s.b.msgh_descriptor_count = 1;
  s.d.address = names;
  s.d.count = 3;
  s.d.disposition = MOVE;
  s.d.type = MACH_MSG_OOL_PORTS_DESCRIPTOR;
  printf("an array with two moves: %#x\n", mach_msg(&s.h, MACH_SEND_MSG | MACH_SEND_TIMEOUT, sizeof s, 0, 0, 0, 0));
  refs("b", b);
  receive(a);
}

int main(void) {
  mach_port_t a, b, o;

  a = both();
  send("header: move and move", a, MOVE, a, MOVE, 0);
  refs("a", a);
  a = both();
  mach_port_mod_refs(SELF, a, MACH_PORT_RIGHT_SEND, 1);
  send("the same with two references", a, MOVE, a, MOVE, 0);
  refs("a", a);
  receive(a);
  a = both();
  send("header: move and copy", a, MOVE, a, COPY, 0);
  refs("a", a);
  receive(a);
  a = both();
  send("header: copy and move", a, COPY, a, MOVE, 0);
  refs("a", a);
  receive(a);
  a = receive_right();
  o = once(a);
  send("header: a send-once right twice", o, MOVE_ONCE, o, MOVE_ONCE, 0);
  refs("o", o);

  a = both();
  descriptor(0, a, MOVE);
  send("header copy, descriptor move", a, COPY, 0, 0, 1);
  refs("a", a);
  receive(a);
  refs("a", a);
  a = both();
  descriptor(0, a, COPY);
  send("header move, descriptor copy", a, MOVE, 0, 0, 1);
  refs("a", a);
  receive(a);

  a = both();
  b = both();
  descriptor(0, b, MOVE);
  descriptor(1, b, MOVE);
  send("two moves", a, COPY, 0, 0, 2);
  refs("a", a);
  refs("b", b);
  receive(a);
  a = both();
  b = both();
  descriptor(0, b, COPY);
  descriptor(1, b, MOVE);
  send("copy and move", a, COPY, 0, 0, 2);
  refs("b", b);
  receive(a);
  refs("b", b);
  a = both();
  b = both();
  descriptor(0, b, MOVE);
  descriptor(1, b, COPY);
  send("move and copy, with a reply port", a, COPY, a, MAKE_ONCE, 2);
  refs("b", b);
  receive(a);
  a = both();
  b = receive_right();
  descriptor(0, b, MOVE_RECEIVE);
  descriptor(1, b, MOVE_RECEIVE);
  send("two moves of a receive right", a, COPY, 0, 0, 2);
  refs("b", b);
  a = both();
  b = receive_right();
  o = once(b);
  descriptor(0, o, MOVE_ONCE);
  descriptor(1, o, MOVE_ONCE);
  send("two moves of a send-once right", a, COPY, 0, 0, 2);
  refs("o", o);
  receive(b);
  send_array();

  a = both();
  descriptor(0, a, MOVE_RECEIVE);
  send("the receive right of the destination", a, COPY, 0, 0, 1);
  refs("a", a);
  return 0;
}
