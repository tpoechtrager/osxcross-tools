/* Mach IPC inside one task: port rights and their reference counts, mach_msg with simple and complex messages
   (port rights, out-of-line memory and ports), timeouts, queue limits, port sets, dead names, send-once reply ports,
   mach_port_construct, MIG reply ports and the bootstrap name service. The printed values are compared with what
   macOS 26 prints (mach-ipc.expected); port names differ between systems and are not printed. */
#include <mach/mach.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

/* The iOS SDKs have no <servers/bootstrap.h>. */
extern mach_port_t bootstrap_port;
kern_return_t bootstrap_look_up(mach_port_t bp, const char* name, mach_port_t* sp);
kern_return_t bootstrap_register(mach_port_t bp, const char* name, mach_port_t sp);
kern_return_t bootstrap_check_in(mach_port_t bp, const char* name, mach_port_t* sp);
const char* bootstrap_strerror(kern_return_t r);

/* A Mach trap that the SDK headers do not declare. */
extern mach_port_t mach_reply_port(void);

#define P(fmt, ...) printf(fmt "\n", ##__VA_ARGS__)

static long long now_ms(void) {
  struct timeval tv;

  gettimeofday(&tv, 0);
  return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static mach_port_t task;

static mach_port_t new_port(void) {
  mach_port_t p = MACH_PORT_NULL;
  kern_return_t r = mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &p);

  if (r != KERN_SUCCESS) {
    P("mach_port_allocate: %#x", r);
    exit(1);
  }

  return p;
}

static void show_port(const char* what, mach_port_t p) {
  mach_port_type_t t = 0;
  mach_port_urefs_t s = 0, so = 0, rcv = 0, dead = 0, set = 0;
  kern_return_t r = mach_port_type(task, p, &t);

  mach_port_get_refs(task, p, MACH_PORT_RIGHT_SEND, &s);
  mach_port_get_refs(task, p, MACH_PORT_RIGHT_SEND_ONCE, &so);
  mach_port_get_refs(task, p, MACH_PORT_RIGHT_RECEIVE, &rcv);
  mach_port_get_refs(task, p, MACH_PORT_RIGHT_DEAD_NAME, &dead);
  mach_port_get_refs(task, p, MACH_PORT_RIGHT_PORT_SET, &set);
  P("%s: type r=%#x t=%#x refs send=%u once=%u recv=%u dead=%u set=%u", what, r, t, s, so, rcv, dead, set);
}

typedef struct {
  mach_msg_header_t h;
  char body[64];
} small_msg;

typedef struct {
  mach_msg_header_t h;
  char body[64];
  mach_msg_audit_trailer_t t;
  char spare[64];
} small_rcv;

static kern_return_t send_simple(mach_port_t dest, int disp, mach_msg_id_t id, const char* text,
                                 mach_msg_option_t opt, mach_msg_timeout_t tmo) {
  small_msg m;

  memset(&m, 0, sizeof m);
  m.h.msgh_bits = MACH_MSGH_BITS(disp, 0);
  m.h.msgh_size = sizeof m;
  m.h.msgh_remote_port = dest;
  m.h.msgh_id = id;
  strcpy(m.body, text);
  return mach_msg(&m.h, MACH_SEND_MSG | opt, sizeof m, 0, MACH_PORT_NULL, tmo, MACH_PORT_NULL);
}

static kern_return_t recv_simple(mach_port_t port, small_rcv* m, mach_msg_option_t opt, mach_msg_size_t size,
                                 mach_msg_timeout_t tmo) {
  memset(m, 0, sizeof *m);
  return mach_msg(&m->h, MACH_RCV_MSG | opt, 0, size, port, tmo, MACH_PORT_NULL);
}

/* A message without a body. Prints only if something is wrong: the runtime once copied 4 GB for it. */
static void header_only(void) {
  mach_port_t p = new_port();
  long long t = now_ms();
  mach_msg_header_t h;
  small_rcv m;

  memset(&h, 0, sizeof h);
  h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
  h.msgh_size = sizeof h;
  h.msgh_remote_port = p;
  kern_return_t s = mach_msg(&h, MACH_SEND_MSG, sizeof h, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  kern_return_t r = recv_simple(p, &m, 0, sizeof m, 0);

  t = now_ms() - t;
  if (s || r || m.h.msgh_size != sizeof h || t > 1000)
    P("header only: send %#x, receive %#x, size %u, %lld ms", s, r, m.h.msgh_size, t);
}

static void rights(void) {
  mach_port_t p = new_port(), q = new_port();
  kern_return_t r;

  show_port("receive", p);
  P("insert make_send: %#x", mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND));
  show_port("receive+send", p);
  P("insert make_send again: %#x", mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND));
  show_port("send x2", p);
  P("insert under other name: %#x", mach_port_insert_right(task, q, p, MACH_MSG_TYPE_MAKE_SEND));
  P("insert copy_send: %#x", mach_port_insert_right(task, p, p, MACH_MSG_TYPE_COPY_SEND));
  show_port("send x3", p);
  P("mod_refs send -1: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_SEND, -1));
  P("mod_refs send -5: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_SEND, -5));
  P("mod_refs send +1: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_SEND, 1));
  P("mod_refs receive +1: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_RECEIVE, 1));
  P("mod_refs send_once -1: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_SEND_ONCE, -1));
  show_port("send x3 again", p);
  P("deallocate: %#x", mach_port_deallocate(task, p));
  show_port("send x2 after deallocate", p);
  P("deallocate x2: %#x %#x", mach_port_deallocate(task, p), mach_port_deallocate(task, p));
  show_port("receive only", p);
  P("deallocate receive only: %#x", mach_port_deallocate(task, p));
  P("mod_refs send -1 without send: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_SEND, -1));
  P("insert make_send_once: %#x", mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND_ONCE));
  P("insert move_receive: %#x", mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MOVE_RECEIVE));
  P("mod_refs receive -1: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_RECEIVE, -1));
  show_port("destroyed", p);
  r = mach_port_mod_refs(task, p, MACH_PORT_RIGHT_RECEIVE, -1);
  P("mod_refs receive -1 again: %#x", r);
  P("deallocate unknown name: %#x", mach_port_deallocate(task, 0x7ffff00));
  P("allocate bad right: %#x", mach_port_allocate(task, 99, &p));
  P("allocate dead name: %#x", mach_port_allocate(task, MACH_PORT_RIGHT_DEAD_NAME, &p));
  show_port("allocated dead name", p);
  P("mod_refs dead +2: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_DEAD_NAME, 2));
  show_port("dead name x3", p);
  P("mod_refs dead -3: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_DEAD_NAME, -3));
  show_port("dead name gone", p);
  P("allocate_name: %#x", mach_port_allocate_name(task, MACH_PORT_RIGHT_RECEIVE, 0x7f0103));
  show_port("allocate_name", 0x7f0103);
  P("allocate_name again: %#x", mach_port_allocate_name(task, MACH_PORT_RIGHT_RECEIVE, 0x7f0103));
  P("destroy: %#x", mach_port_destroy(task, 0x7f0103));
  show_port("destroy", 0x7f0103);
  mach_port_mod_refs(task, q, MACH_PORT_RIGHT_RECEIVE, -1);
}

static void simple(void) {
  mach_port_t p = new_port();
  small_rcv m;
  kern_return_t r;
  long long t0;
  mach_port_status_t st;
  mach_port_limits_t lim;
  mach_msg_type_number_t n;
  int i;

  P("send make_send: %#x", send_simple(p, MACH_MSG_TYPE_MAKE_SEND, 100, "hello", 0, 0));
  show_port("after make_send in message", p);
  r = recv_simple(p, &m, 0, sizeof m, 0);
  P("receive: %#x id=%d size=%u bits=%#x local=%d remote=%d voucher=%d body=%s trailer type=%u size=%u",
    r, m.h.msgh_id, m.h.msgh_size, m.h.msgh_bits, m.h.msgh_local_port == p, m.h.msgh_remote_port,
    m.h.msgh_voucher_port, m.body, m.t.msgh_trailer_type, m.t.msgh_trailer_size);
  P("send to receive right only: %#x", send_simple(p, MACH_MSG_TYPE_COPY_SEND, 1, "x", 0, 0));
  P("send to null: %#x", send_simple(MACH_PORT_NULL, MACH_MSG_TYPE_COPY_SEND, 1, "x", 0, 0));
  P("send to bad name: %#x", send_simple(0x7ffff00, MACH_MSG_TYPE_COPY_SEND, 1, "x", 0, 0));
  P("send bad disposition: %#x", send_simple(p, 3, 1, "x", 0, 0));
  mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND);
  P("send copy_send: %#x", send_simple(p, MACH_MSG_TYPE_COPY_SEND, 101, "copy", 0, 0));
  show_port("after copy_send", p);
  P("send move_send: %#x", send_simple(p, MACH_MSG_TYPE_MOVE_SEND, 102, "move", 0, 0));
  show_port("after move_send", p);
  r = recv_simple(p, &m, MACH_RCV_TRAILER_TYPE(MACH_MSG_TRAILER_FORMAT_0) |
                  MACH_RCV_TRAILER_ELEMENTS(MACH_RCV_TRAILER_AUDIT), sizeof m, 0);
  P("receive audit trailer: %#x id=%d bits=%#x trailer size=%u seqno=%u uid=%d pid=%d", r, m.h.msgh_id,
    m.h.msgh_bits, m.t.msgh_trailer_size, m.t.msgh_seqno, m.t.msgh_sender.val[0] == geteuid(),
    (pid_t)m.t.msgh_audit.val[5] == getpid());
  r = recv_simple(p, &m, MACH_RCV_TRAILER_ELEMENTS(MACH_RCV_TRAILER_SEQNO), sizeof m, 0);
  P("receive seqno trailer: %#x id=%d bits=%#x trailer size=%u seqno=%u", r, m.h.msgh_id, m.h.msgh_bits,
    m.t.msgh_trailer_size, m.t.msgh_seqno);
  r = recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof m, 0);
  P("receive empty, timeout 0: %#x", r);
  t0 = now_ms();
  r = recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof m, 100);
  P("receive empty, timeout 100: %#x waited=%d", r, now_ms() - t0 >= 90);
  P("receive bad name: %#x", recv_simple(0x7ffff00, &m, MACH_RCV_TIMEOUT, sizeof m, 0));
  P("receive null: %#x", recv_simple(MACH_PORT_NULL, &m, MACH_RCV_TIMEOUT, sizeof m, 0));

  /* Too large: without MACH_RCV_LARGE the message is destroyed, with it the message stays queued. */
  mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND);
  send_simple(p, MACH_MSG_TYPE_COPY_SEND, 200, "big", 0, 0);
  r = recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof(mach_msg_header_t) + 8, 0);
  P("too large: %#x size=%u id=%d", r, m.h.msgh_size, m.h.msgh_id);
  P("too large, then: %#x", recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof m, 0));
  send_simple(p, MACH_MSG_TYPE_COPY_SEND, 201, "big", 0, 0);
  r = recv_simple(p, &m, MACH_RCV_TIMEOUT | MACH_RCV_LARGE, sizeof(mach_msg_header_t) + 8, 0);
  P("too large with RCV_LARGE: %#x size=%u id=%d", r, m.h.msgh_size, m.h.msgh_id);
  r = recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof m, 0);
  P("then: %#x id=%d", r, m.h.msgh_id);
  r = recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof(mach_msg_header_t) + 64, 0);
  P("buffer without trailer room: %#x", r);
  send_simple(p, MACH_MSG_TYPE_COPY_SEND, 202, "fit", 0, 0);
  r = recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof(mach_msg_header_t) + 64, 0);
  P("message fits, trailer does not: %#x size=%u", r, m.h.msgh_size);
  r = recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof m, 0);
  P("then: %#x id=%d", r, m.h.msgh_id);

  /* The queue limit (MACH_PORT_QLIMIT_DEFAULT) and the status. */
  n = MACH_PORT_LIMITS_INFO_COUNT;
  r = mach_port_get_attributes(task, p, MACH_PORT_LIMITS_INFO, (mach_port_info_t)&lim, &n);
  P("limits: %#x qlimit=%u count=%u", r, lim.mpl_qlimit, n);
  for (i = 0; i < 7; i++) {
    r = send_simple(p, MACH_MSG_TYPE_COPY_SEND, 300 + i, "q", MACH_SEND_TIMEOUT, 0);
    P("send %d: %#x", i, r);
  }
  n = MACH_PORT_RECEIVE_STATUS_COUNT;
  r = mach_port_get_attributes(task, p, MACH_PORT_RECEIVE_STATUS, (mach_port_info_t)&st, &n);
  P("status: %#x msgcount=%u qlimit=%u seqno=%u mscount=%u srights=%d sorights=%u count=%u", r, st.mps_msgcount,
    st.mps_qlimit, st.mps_seqno, st.mps_mscount, st.mps_srights, st.mps_sorights, n);
  lim.mpl_qlimit = 2;
  P("set qlimit 2: %#x", mach_port_set_attributes(task, p, MACH_PORT_LIMITS_INFO, (mach_port_info_t)&lim,
                                                  MACH_PORT_LIMITS_INFO_COUNT));
  for (i = 0; i < 6; i++) {
    r = recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof m, 0);
    P("drain %d: %#x id=%d", i, r, m.h.msgh_id);
  }
  for (i = 0; i < 3; i++)
    P("send with qlimit 2, %d: %#x", i, send_simple(p, MACH_MSG_TYPE_COPY_SEND, 400 + i, "q", MACH_SEND_TIMEOUT, 0));
  while (recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof m, 0) == 0)
    ;
  lim.mpl_qlimit = 0;
  P("set qlimit 0: %#x", mach_port_set_attributes(task, p, MACH_PORT_LIMITS_INFO, (mach_port_info_t)&lim,
                                                  MACH_PORT_LIMITS_INFO_COUNT));
  P("send with qlimit 0: %#x", send_simple(p, MACH_MSG_TYPE_COPY_SEND, 500, "q", MACH_SEND_TIMEOUT, 0));
  lim.mpl_qlimit = MACH_PORT_QLIMIT_MAX + 1;
  P("set qlimit max+1: %#x", mach_port_set_attributes(task, p, MACH_PORT_LIMITS_INFO, (mach_port_info_t)&lim,
                                                      MACH_PORT_LIMITS_INFO_COUNT));
  mach_port_destruct(task, p, -2, 0);
}

/* A request with a send-once reply right, answered by the receiver. */
static void reply_ports(void) {
  mach_port_t srv = new_port(), rp = mig_get_reply_port(), rp2 = mig_get_reply_port(), once;
  small_msg req;
  small_rcv m;
  kern_return_t r;

  /* macOS 26 restricts what the MIG reply port can be used for: the exchanges below use a port of their own. */
  P("mig_get_reply_port twice equal: %d nonzero: %d", rp == rp2, rp != 0);
  show_port("mig reply port", rp);
  mig_dealloc_reply_port(rp);
  rp2 = mig_get_reply_port();
  P("new mig reply port after dealloc: %d", rp2 != 0);
  rp = new_port();
  mach_port_insert_right(task, srv, srv, MACH_MSG_TYPE_MAKE_SEND);
  memset(&req, 0, sizeof req);
  req.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
  req.h.msgh_size = sizeof req;
  req.h.msgh_remote_port = srv;
  req.h.msgh_local_port = rp;
  req.h.msgh_id = 600;
  r = mach_msg(&req.h, MACH_SEND_MSG, sizeof req, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  P("request: %#x", r);
  r = recv_simple(srv, &m, 0, sizeof m, 0);
  once = m.h.msgh_remote_port;
  P("server receive: %#x bits=%#x reply is new name=%d", r, m.h.msgh_bits, once != rp && once != 0);
  show_port("send-once right", once);
  memset(&req, 0, sizeof req);
  req.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
  req.h.msgh_size = sizeof req;
  req.h.msgh_remote_port = once;
  req.h.msgh_id = 700;
  r = mach_msg(&req.h, MACH_SEND_MSG, sizeof req, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  P("reply: %#x", r);
  show_port("send-once right after reply", once);
  r = recv_simple(rp, &m, MACH_RCV_TIMEOUT, sizeof m, 1000);
  P("client receive: %#x id=%d bits=%#x local=%d", r, m.h.msgh_id, m.h.msgh_bits, m.h.msgh_local_port == rp);

  /* A send-once right that is deallocated sends a send-once notification to the receive right. */
  memset(&req, 0, sizeof req);
  req.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
  req.h.msgh_size = sizeof req;
  req.h.msgh_remote_port = srv;
  req.h.msgh_local_port = rp;
  req.h.msgh_id = 601;
  mach_msg(&req.h, MACH_SEND_MSG, sizeof req, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  recv_simple(srv, &m, 0, sizeof m, 0);
  P("deallocate send-once: %#x", mach_port_deallocate(task, m.h.msgh_remote_port));
  r = recv_simple(rp, &m, MACH_RCV_TIMEOUT, sizeof m, 1000);
  P("notification: %#x id=%d bits=%#x size=%u", r, m.h.msgh_id, m.h.msgh_bits, m.h.msgh_size);

  /* mach_msg with send and receive in one call, as MIG does. */
  memset(&req, 0, sizeof req);
  req.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
  req.h.msgh_size = sizeof req;
  req.h.msgh_remote_port = srv;
  req.h.msgh_local_port = rp;
  req.h.msgh_id = 602;
  r = mach_msg(&req.h, MACH_SEND_MSG | MACH_RCV_MSG | MACH_RCV_TIMEOUT, sizeof req, sizeof m, rp, 50,
               MACH_PORT_NULL);
  P("send+receive without reply: %#x", r);
  recv_simple(srv, &m, MACH_RCV_TIMEOUT, sizeof m, 0);
  mach_port_deallocate(task, m.h.msgh_remote_port);
  recv_simple(rp, &m, MACH_RCV_TIMEOUT, sizeof m, 0);
  r = mach_msg(&req.h, MACH_SEND_MSG | MACH_RCV_MSG | MACH_RCV_TIMEOUT, sizeof req, sizeof m, 0x7ffff00, 50,
               MACH_PORT_NULL);
  P("send+receive on bad name: %#x", r);
  recv_simple(srv, &m, MACH_RCV_TIMEOUT, sizeof m, 0);
  show_port("pending send-once", m.h.msgh_remote_port);
  mach_port_deallocate(task, m.h.msgh_remote_port);
  recv_simple(rp, &m, MACH_RCV_TIMEOUT, sizeof m, 0);

  mach_port_mod_refs(task, rp, MACH_PORT_RIGHT_RECEIVE, -1);
  rp = mach_reply_port();
  show_port("mach_reply_port", rp);
  mach_port_mod_refs(task, rp, MACH_PORT_RIGHT_RECEIVE, -1);
  mach_port_destruct(task, srv, -1, 0);
}

typedef struct {
  mach_msg_header_t h;
  mach_msg_body_t b;
  mach_msg_port_descriptor_t port;
  mach_msg_ool_descriptor_t ool;
  mach_msg_ool_ports_descriptor_t ports;
  int tail;
} complex_msg;

typedef struct {
  complex_msg m;
  mach_msg_trailer_t t;
  char spare[64];
} complex_rcv;

static void complex_messages(void) {
  mach_port_t p = new_port(), a = new_port(), b = new_port(), c = new_port(), arr[2];
  char* data = malloc(10000);
  complex_msg m;
  complex_rcv rm;
  kern_return_t r;
  mach_port_t* got;
  int i, same = 1;

  for (i = 0; i < 10000; i++)
    data[i] = (char)(i * 7);
  mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND);
  mach_port_insert_right(task, b, b, MACH_MSG_TYPE_MAKE_SEND);
  memset(&m, 0, sizeof m);
  m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0) | MACH_MSGH_BITS_COMPLEX;
  m.h.msgh_size = sizeof m;
  m.h.msgh_remote_port = p;
  m.h.msgh_id = 800;
  m.b.msgh_descriptor_count = 3;
  m.port.name = a;
  m.port.disposition = MACH_MSG_TYPE_MAKE_SEND;
  m.port.type = MACH_MSG_PORT_DESCRIPTOR;
  m.ool.address = data;
  m.ool.size = 10000;
  m.ool.deallocate = 0;
  m.ool.copy = MACH_MSG_VIRTUAL_COPY;
  m.ool.type = MACH_MSG_OOL_DESCRIPTOR;
  arr[0] = b;
  arr[1] = c;
  m.ports.address = arr;
  m.ports.count = 2;
  m.ports.deallocate = 0;
  m.ports.copy = MACH_MSG_PHYSICAL_COPY;
  m.ports.disposition = MACH_MSG_TYPE_MAKE_SEND;
  m.ports.type = MACH_MSG_OOL_PORTS_DESCRIPTOR;
  m.tail = 0x12345678;
  r = mach_msg(&m.h, MACH_SEND_MSG, sizeof m, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  P("send complex: %#x", r);
  show_port("a with right in flight", a);
  memset(&rm, 0, sizeof rm);
  r = mach_msg(&rm.m.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof rm, p, 0, MACH_PORT_NULL);
  P("receive complex: %#x bits=%#x size_ok=%d count=%u tail=%#x", r, rm.m.h.msgh_bits,
    rm.m.h.msgh_size == sizeof m, rm.m.b.msgh_descriptor_count, rm.m.tail);
  P("port descriptor: same name=%d disposition=%u type=%u", rm.m.port.name == a, rm.m.port.disposition,
    rm.m.port.type);
  show_port("a after receive", a);
  P("ool: new address=%d size=%u copy=%u deallocate=%u type=%u equal=%d", rm.m.ool.address != data,
    rm.m.ool.size, rm.m.ool.copy, rm.m.ool.deallocate, rm.m.ool.type,
    rm.m.ool.address && memcmp(rm.m.ool.address, data, 10000) == 0);
  got = rm.m.ports.address;
  P("ool ports: count=%u disposition=%u type=%u copy=%u deallocate=%u names=%d %d", rm.m.ports.count,
    rm.m.ports.disposition, rm.m.ports.type, rm.m.ports.copy, rm.m.ports.deallocate, got && got[0] == b,
    got && got[1] == c);
  show_port("b after receive", b);
  show_port("c after receive", c);
  if (rm.m.ool.address)
    vm_deallocate(task, (vm_address_t)rm.m.ool.address, rm.m.ool.size);
  if (got)
    vm_deallocate(task, (vm_address_t)got, 2 * sizeof(mach_port_t));

  /* Moving the receive right of a port in a message; the receiver gets it back under the same name. */
  memset(&m, 0, sizeof m);
  m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0) | MACH_MSGH_BITS_COMPLEX;
  m.h.msgh_size = sizeof m;
  m.h.msgh_remote_port = p;
  m.h.msgh_id = 801;
  m.b.msgh_descriptor_count = 1;
  m.port.name = c;
  m.port.disposition = MACH_MSG_TYPE_MOVE_RECEIVE;
  m.port.type = MACH_MSG_PORT_DESCRIPTOR;
  m.ool.type = MACH_MSG_OOL_DESCRIPTOR; /* ignored: only one descriptor */
  r = mach_msg(&m.h, MACH_SEND_MSG, sizeof m, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  P("send move_receive: %#x", r);
  show_port("c in flight", c);
  memset(&rm, 0, sizeof rm);
  r = mach_msg(&rm.m.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof rm, p, 0, MACH_PORT_NULL);
  P("receive move_receive: %#x disposition=%u", r, rm.m.port.disposition);
  show_port("c received", rm.m.port.name);

  /* A descriptor with a right the sender does not have: the message is not sent. */
  memset(&m, 0, sizeof m);
  m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0) | MACH_MSGH_BITS_COMPLEX;
  m.h.msgh_size = sizeof m;
  m.h.msgh_remote_port = p;
  m.b.msgh_descriptor_count = 1;
  m.port.name = 0x7ffff00;
  m.port.disposition = MACH_MSG_TYPE_COPY_SEND;
  m.port.type = MACH_MSG_PORT_DESCRIPTOR;
  P("send bad port descriptor: %#x", mach_msg(&m.h, MACH_SEND_MSG, sizeof m, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL));
  P("then receive: %#x", mach_msg(&rm.m.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof rm, p, 0, MACH_PORT_NULL));

  /* mach_msg_destroy releases the rights and memory of a received message. */
  memset(&m, 0, sizeof m);
  m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0) | MACH_MSGH_BITS_COMPLEX;
  m.h.msgh_size = sizeof m;
  m.h.msgh_remote_port = p;
  m.b.msgh_descriptor_count = 2;
  m.port.name = b;
  m.port.disposition = MACH_MSG_TYPE_COPY_SEND;
  m.port.type = MACH_MSG_PORT_DESCRIPTOR;
  m.ool.address = data;
  m.ool.size = 100;
  m.ool.copy = MACH_MSG_PHYSICAL_COPY;
  m.ool.type = MACH_MSG_OOL_DESCRIPTOR;
  mach_msg(&m.h, MACH_SEND_MSG, sizeof m, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  show_port("b in flight", b);
  mach_msg(&rm.m.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof rm, p, 0, MACH_PORT_NULL);
  show_port("b received", b);
  mach_msg_destroy(&rm.m.h);
  show_port("b after mach_msg_destroy", b);

  for (i = 0; i < 100; i++)
    same &= data[i] == (char)(i * 7);
  P("data unchanged: %d", same);
  free(data);
  mach_port_destruct(task, p, -1, 0);
  mach_port_mod_refs(task, a, MACH_PORT_RIGHT_RECEIVE, -1);
  mach_port_destruct(task, b, -1, 0);
  mach_port_mod_refs(task, rm.m.port.name, MACH_PORT_RIGHT_RECEIVE, -1);
}

static void port_sets(void) {
  mach_port_t set, a = new_port(), b = new_port(), set2;
  small_rcv m;
  kern_return_t r;
  mach_port_name_array_t members;
  mach_msg_type_number_t n;

  P("allocate set: %#x", mach_port_allocate(task, MACH_PORT_RIGHT_PORT_SET, &set));
  show_port("set", set);
  P("move a: %#x", mach_port_move_member(task, a, set));
  P("insert b: %#x", mach_port_insert_member(task, b, set));
  P("insert b again: %#x", mach_port_insert_member(task, b, set));
  r = mach_port_get_set_status(task, set, &members, &n);
  P("set status: %#x count=%u", r, n);
  if (r == 0)
    vm_deallocate(task, (vm_address_t)members, n * sizeof *members);
  mach_port_insert_right(task, b, b, MACH_MSG_TYPE_MAKE_SEND);
  send_simple(b, MACH_MSG_TYPE_COPY_SEND, 900, "to b", 0, 0);
  r = recv_simple(set, &m, MACH_RCV_TIMEOUT, sizeof m, 0);
  P("receive on set: %#x id=%d from b=%d", r, m.h.msgh_id, m.h.msgh_local_port == b);
  send_simple(b, MACH_MSG_TYPE_COPY_SEND, 901, "to b", 0, 0);
  r = recv_simple(b, &m, MACH_RCV_TIMEOUT, sizeof m, 0);
  P("receive on member: %#x id=%d", r, m.h.msgh_id);
  P("receive on empty set: %#x", recv_simple(set, &m, MACH_RCV_TIMEOUT, sizeof m, 0));
  P("send to set: %#x", send_simple(set, MACH_MSG_TYPE_COPY_SEND, 1, "x", 0, 0));
  P("extract a: %#x", mach_port_extract_member(task, a, set));
  P("extract a again: %#x", mach_port_extract_member(task, a, set));
  P("move b out (null): %#x", mach_port_move_member(task, b, MACH_PORT_NULL));
  P("allocate set2: %#x", mach_port_allocate(task, MACH_PORT_RIGHT_PORT_SET, &set2));
  P("move a to set2: %#x", mach_port_move_member(task, a, set2));
  P("move a to set: %#x", mach_port_move_member(task, a, set));
  r = mach_port_get_set_status(task, set2, &members, &n);
  P("set2 status: %#x count=%u", r, n);
  if (r == 0)
    vm_deallocate(task, (vm_address_t)members, n * sizeof *members);
  P("destroy set with member: %#x", mach_port_mod_refs(task, set, MACH_PORT_RIGHT_PORT_SET, -1));
  show_port("a after set destroyed", a);
  show_port("set after destroy", set);
  P("deallocate set2: %#x", mach_port_mod_refs(task, set2, MACH_PORT_RIGHT_PORT_SET, -1));
  mach_port_mod_refs(task, a, MACH_PORT_RIGHT_RECEIVE, -1);
  mach_port_destruct(task, b, -1, 0);
}

static void dead_names(void) {
  mach_port_t p = new_port(), once_name;
  small_rcv m;
  small_msg req;
  kern_return_t r;

  mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND);
  mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND);
  P("destroy receive with sends: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_RECEIVE, -1));
  show_port("dead name", p);
  P("send to dead name: %#x", send_simple(p, MACH_MSG_TYPE_COPY_SEND, 1, "x", 0, 0));
  P("receive on dead name: %#x", recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof m, 0));
  P("deallocate dead: %#x", mach_port_deallocate(task, p));
  show_port("dead name after deallocate", p);
  P("deallocate dead: %#x", mach_port_deallocate(task, p));
  show_port("dead name gone", p);

  /* A send-once right whose port dies becomes a dead name too. */
  p = new_port();
  r = mach_port_extract_right(task, p, MACH_MSG_TYPE_MAKE_SEND_ONCE, &once_name, &(mach_msg_type_name_t){0});
  P("extract make_send_once: %#x new name=%d", r, once_name != p);
  show_port("extracted send-once", once_name);
  mach_port_mod_refs(task, p, MACH_PORT_RIGHT_RECEIVE, -1);
  show_port("send-once after port died", once_name);
  memset(&req, 0, sizeof req);
  req.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
  req.h.msgh_size = sizeof req;
  req.h.msgh_remote_port = once_name;
  P("send to dead send-once: %#x", mach_msg(&req.h, MACH_SEND_MSG, sizeof req, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL));
  show_port("dead send-once after send", once_name);
  mach_port_deallocate(task, once_name);

  /* Messages queued on a port that dies are destroyed with their rights. */
  {
    mach_port_t q = new_port(), carried = new_port();
    struct {
      mach_msg_header_t h;
      mach_msg_body_t b;
      mach_msg_port_descriptor_t d;
    } cm;

    mach_port_insert_right(task, q, q, MACH_MSG_TYPE_MAKE_SEND);
    memset(&cm, 0, sizeof cm);
    cm.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0) | MACH_MSGH_BITS_COMPLEX;
    cm.h.msgh_size = sizeof cm;
    cm.h.msgh_remote_port = q;
    cm.b.msgh_descriptor_count = 1;
    cm.d.name = carried;
    cm.d.disposition = MACH_MSG_TYPE_MOVE_RECEIVE;
    cm.d.type = MACH_MSG_PORT_DESCRIPTOR;
    P("queue receive right: %#x", mach_msg(&cm.h, MACH_SEND_MSG, sizeof cm, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL));
    mach_port_destruct(task, q, -1, 0);
    show_port("carried after queue died", carried);
  }
}

static mach_port_t tport;
static volatile kern_return_t tres;
static volatile int tid;

static void* receiver(void* arg) {
  small_rcv m;

  (void)arg;
  tres = recv_simple(tport, &m, 0, sizeof m, 0);
  tid = m.h.msgh_id;
  return 0;
}

static void* timed_receiver(void* arg) {
  small_rcv m;

  (void)arg;
  tres = recv_simple(tport, &m, MACH_RCV_TIMEOUT, sizeof m, 10000);
  return 0;
}

static void threads(void) {
  pthread_t t;
  int i;

  tport = new_port();
  mach_port_insert_right(task, tport, tport, MACH_MSG_TYPE_MAKE_SEND);
  pthread_create(&t, 0, receiver, 0);
  usleep(50000);
  P("send to waiting thread: %#x", send_simple(tport, MACH_MSG_TYPE_COPY_SEND, 1000, "wake", 0, 0));
  pthread_join(t, 0);
  P("thread received: %#x id=%d", tres, tid);

  pthread_create(&t, 0, timed_receiver, 0);
  usleep(50000);
  P("destroy port of waiting thread: %#x", mach_port_mod_refs(task, tport, MACH_PORT_RIGHT_RECEIVE, -1));
  pthread_join(t, 0);
  P("thread result: %#x", tres);
  mach_port_deallocate(task, tport);

  /* A sender blocked by the queue limit continues when the receiver takes a message. */
  tport = new_port();
  mach_port_insert_right(task, tport, tport, MACH_MSG_TYPE_MAKE_SEND);
  for (i = 0; i < 5; i++)
    send_simple(tport, MACH_MSG_TYPE_COPY_SEND, 1100 + i, "fill", 0, 0);
  pthread_create(&t, 0, receiver, 0);
  P("blocked send: %#x", send_simple(tport, MACH_MSG_TYPE_COPY_SEND, 1105, "more", MACH_SEND_TIMEOUT, 5000));
  pthread_join(t, 0);
  P("thread received: %#x id=%d", tres, tid);
  mach_port_destruct(task, tport, -1, 0);
}

static void construct(void) {
  mach_port_options_t o;
  mach_port_t p;
  mach_port_limits_t lim;
  mach_msg_type_number_t n = MACH_PORT_LIMITS_INFO_COUNT;

  memset(&o, 0, sizeof o);
  o.flags = MPO_INSERT_SEND_RIGHT | MPO_QLIMIT;
  o.mpl.mpl_qlimit = 3;
  P("construct: %#x", mach_port_construct(task, &o, 0, &p));
  show_port("constructed", p);
  mach_port_get_attributes(task, p, MACH_PORT_LIMITS_INFO, (mach_port_info_t)&lim, &n);
  P("qlimit: %u", lim.mpl_qlimit);
  P("destruct with wrong srdelta: %#x", mach_port_destruct(task, p, -2, 0));
  show_port("after failed destruct", p);
  P("destruct: %#x", mach_port_destruct(task, p, -1, 0));
  show_port("destructed", p);
  memset(&o, 0, sizeof o);
  o.flags = MPO_CONTEXT_AS_GUARD;
  P("construct guarded: %#x", mach_port_construct(task, &o, 0x1234, &p));
  P("destruct with wrong guard: skipped");
  P("destruct guarded: %#x", mach_port_destruct(task, p, 0, 0x1234));
}

static void bootstrap(void) {
  mach_port_t bp = MACH_PORT_NULL, p = new_port(), found = MACH_PORT_NULL, chk = MACH_PORT_NULL;
  char name[128];
  kern_return_t r;

  r = task_get_special_port(task, TASK_BOOTSTRAP_PORT, &bp);
  P("task_get_special_port: %#x equal=%d nonzero=%d", r, bp == bootstrap_port, bp != 0);
  r = task_get_bootstrap_port(task, &bp);
  P("task_get_bootstrap_port: %#x equal=%d", r, bp == bootstrap_port);
  snprintf(name, sizeof name, "org.macho-run.selftest.ipc.%d", (int)getpid());
  r = bootstrap_look_up(bootstrap_port, name, &found);
  P("look_up unknown: %d (%s)", r, bootstrap_strerror(r));
  mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND);
  r = bootstrap_register(bootstrap_port, name, p);
  P("register: %d", r);
  r = bootstrap_look_up(bootstrap_port, name, &found);
  P("look_up: %d same name=%d", r, found == p);
  show_port("registered port", p);
  P("send to looked up: %#x", send_simple(found, MACH_MSG_TYPE_COPY_SEND, 1200, "boot", 0, 0));
  {
    small_rcv m;

    r = recv_simple(p, &m, MACH_RCV_TIMEOUT, sizeof m, 1000);
    P("receive: %#x id=%d", r, m.h.msgh_id);
  }
  r = bootstrap_register(bootstrap_port, name, p);
  P("register again: %d", r);
  r = bootstrap_check_in(bootstrap_port, name, &chk);
  P("check_in registered: %d", r);
  snprintf(name, sizeof name, "org.macho-run.selftest.checkin.%d", (int)getpid());
  r = bootstrap_check_in(bootstrap_port, name, &chk);
  P("check_in unknown: %d", r);
  P("look_up null: %d", bootstrap_look_up(MACH_PORT_NULL, name, &found));
  P("destruct registered: %#x", mach_port_destruct(task, p, -2, 0));
  for (r = 1100; r <= 1106; r++)
    P("bootstrap_strerror(%d): %s", r, bootstrap_strerror(r));
}

/* Port-destroyed, dead-name and no-senders notifications within the task. */
static void notifications(void) {
  mach_port_t np = new_port(), p = new_port(), prev = 1;
  struct {
    mach_msg_header_t h;
    mach_msg_body_t b;
    mach_msg_port_descriptor_t d;
    char spare[128];
  } m;
  kern_return_t r;

  mach_port_insert_right(task, p, p, MACH_MSG_TYPE_MAKE_SEND);
  send_simple(p, MACH_MSG_TYPE_COPY_SEND, 1300, "kept", 0, 0);
  r = mach_port_request_notification(task, p, MACH_NOTIFY_PORT_DESTROYED, 0, np, MACH_MSG_TYPE_MAKE_SEND_ONCE, &prev);
  P("request port-destroyed: %#x previous=%u", r, prev);
  P("destroy receive right: %#x", mach_port_mod_refs(task, p, MACH_PORT_RIGHT_RECEIVE, -1));
  show_port("port after destroy", p);
  memset(&m, 0, sizeof m);
  r = mach_msg(&m.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof m, np, 1000, MACH_PORT_NULL);
  P("port-destroyed notification: %#x id=%d bits=%#x size=%u count=%u disposition=%u same name=%d", r, m.h.msgh_id,
    m.h.msgh_bits, m.h.msgh_size, m.b.msgh_descriptor_count, m.d.disposition, m.d.name == p);
  show_port("port back", m.d.name);
  {
    small_rcv q;

    r = recv_simple(m.d.name, &q, MACH_RCV_TIMEOUT, sizeof q, 0);
    P("queued message kept: %#x id=%d", r, q.h.msgh_id);
  }

  r = mach_port_request_notification(task, p, MACH_NOTIFY_DEAD_NAME, 0, np, MACH_MSG_TYPE_MAKE_SEND_ONCE, &prev);
  P("request dead-name on a receive right: %#x", r);
  {
    mach_port_t q = new_port(), s;
    mach_msg_type_name_t t;

    mach_port_extract_right(task, q, MACH_MSG_TYPE_MAKE_SEND_ONCE, &s, &t);
    r = mach_port_request_notification(task, s, MACH_NOTIFY_DEAD_NAME, 0, np, MACH_MSG_TYPE_MAKE_SEND_ONCE, &prev);
    P("request dead-name on a send-once right: %#x previous=%u", r, prev);
    mach_port_mod_refs(task, q, MACH_PORT_RIGHT_RECEIVE, -1);
    memset(&m, 0, sizeof m);
    r = mach_msg(&m.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof m, np, 1000, MACH_PORT_NULL);
    P("dead-name notification: %#x id=%d bits=%#x size=%u name=%d", r, m.h.msgh_id, m.h.msgh_bits, m.h.msgh_size,
      *(mach_port_t*)((char*)&m + 32) == s);
    show_port("dead send-once name", s);
    mach_port_deallocate(task, s);
    mach_port_deallocate(task, s);
  }

  r = mach_port_request_notification(task, p, MACH_NOTIFY_NO_SENDERS, 0, np, MACH_MSG_TYPE_MAKE_SEND_ONCE, &prev);
  P("request no-senders: %#x previous=%u", r, prev);
  P("deallocate the last send right: %#x", mach_port_deallocate(task, p));
  memset(&m, 0, sizeof m);
  r = mach_msg(&m.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof m, np, 1000, MACH_PORT_NULL);
  P("no-senders notification: %#x id=%d bits=%#x size=%u mscount=%u", r, m.h.msgh_id, m.h.msgh_bits, m.h.msgh_size,
    *(unsigned*)((char*)&m + 32));
  mach_port_mod_refs(task, p, MACH_PORT_RIGHT_RECEIVE, -1);
  mach_port_mod_refs(task, np, MACH_PORT_RIGHT_RECEIVE, -1);
}

int main(void) {
  task = mach_task_self();
  setvbuf(stdout, 0, _IOLBF, 0);
  P("== rights");
  header_only();
  rights();
  P("== simple");
  simple();
  P("== reply ports");
  reply_ports();
  P("== complex");
  complex_messages();
  P("== port sets");
  port_sets();
  P("== dead names");
  dead_names();
  P("== threads");
  threads();
  P("== construct");
  construct();
  P("== bootstrap");
  bootstrap();
  P("== notifications");
  notifications();
  P("== end");
  return 0;
}
