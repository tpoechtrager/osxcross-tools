//--- mach-ipc-proc.c
/* Mach IPC between a parent and its child: the parent checks in a bootstrap name and starts the child (posix_spawn of
   itself, or fork with MODE=fork). The child looks the name up and sends a request with a send-once reply right, a
   send right of its own port and out-of-line memory larger than a datagram. The parent answers with a send right
   to another port, the two exchange messages over these rights, and the parent moves the receive right of a port
   with a queued message to the child. After the child has ended, its ports are dead names. Only the parent prints; the child sends what it saw in its last message. The output is compared with what
   macOS 26 prints (mach-ipc-proc.expected). */
#include <mach/mach.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/* The iOS SDKs have no <servers/bootstrap.h>. */
extern mach_port_t bootstrap_port;
kern_return_t bootstrap_look_up(mach_port_t bp, const char* name, mach_port_t* sp);
kern_return_t bootstrap_register(mach_port_t bp, const char* name, mach_port_t sp);
kern_return_t bootstrap_check_in(mach_port_t bp, const char* name, mach_port_t* sp);
const char* bootstrap_strerror(kern_return_t r);

typedef void* posix_spawn_file_actions_t; /* the iOS 4.2 SDK has no spawn.h */
int posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*, void* const*, char* const[], char* const[]);

#define P(fmt, ...) printf(fmt "\n", ##__VA_ARGS__)
#define OOL_SIZE 200000

typedef struct {
  mach_msg_header_t h;
  mach_msg_body_t b;
  mach_msg_port_descriptor_t port;
  mach_msg_ool_descriptor_t ool;
  char text[64];
} request;

typedef struct {
  mach_msg_header_t h;
  mach_msg_body_t b;
  mach_msg_port_descriptor_t port;
} reply_msg;

typedef struct {
  mach_msg_header_t h;
  char text[512];
} text_msg;

typedef struct {
  union {
    request req;
    reply_msg rep;
    text_msg txt;
  } u;
  mach_msg_audit_trailer_t t;
  char spare[256];
} rcv_buf;

static kern_return_t rcv(mach_port_t port, rcv_buf* m, mach_msg_option_t extra) {
  memset(m, 0, sizeof *m);
  return mach_msg(&m->u.txt.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT | extra, 0, sizeof *m, port, 20000, MACH_PORT_NULL);
}

/* The trailer follows the message that arrived, wherever it ends in the buffer. */
static mach_msg_audit_trailer_t* trailer(rcv_buf* m) {
  return (mach_msg_audit_trailer_t*)((char*)m + m->u.txt.h.msgh_size);
}

static char report[512];

#define R(fmt, ...) snprintf(report + strlen(report), sizeof report - strlen(report), fmt "\n", ##__VA_ARGS__)

static int child(const char* name) {
  mach_port_t task = mach_task_self(), srv = 0, cp, rp, pp, mv;
  char* data = malloc(OOL_SIZE);
  char cname[160];
  request req;
  rcv_buf m;
  text_msg t;
  kern_return_t r;
  int i;

  for (i = 0; i < OOL_SIZE; i++)
    data[i] = (char)(i % 251);
  r = bootstrap_look_up(bootstrap_port, name, &srv);
  R("child: look_up: %d", r);
  mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &cp);
  mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &rp);

  memset(&req, 0, sizeof req);
  req.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE) | MACH_MSGH_BITS_COMPLEX;
  req.h.msgh_size = sizeof req;
  req.h.msgh_remote_port = srv;
  req.h.msgh_local_port = rp;
  req.h.msgh_id = 2000;
  req.b.msgh_descriptor_count = 2;
  req.port.name = cp;
  req.port.disposition = MACH_MSG_TYPE_MAKE_SEND;
  req.port.type = MACH_MSG_PORT_DESCRIPTOR;
  req.ool.address = data;
  req.ool.size = OOL_SIZE;
  req.ool.copy = MACH_MSG_VIRTUAL_COPY;
  req.ool.type = MACH_MSG_OOL_DESCRIPTOR;
  strcpy(req.text, "request from the child");
  r = mach_msg(&req.h, MACH_SEND_MSG, sizeof req, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  R("child: send request: %#x", r);

  r = rcv(rp, &m, 0);
  pp = m.u.rep.port.name;
  R("child: reply: %#x id=%d bits=%#x disposition=%u", r, m.u.rep.h.msgh_id, m.u.rep.h.msgh_bits,
    m.u.rep.port.disposition);
  r = rcv(cp, &m, MACH_RCV_TRAILER_ELEMENTS(MACH_RCV_TRAILER_AUDIT));
  R("child: message on own port: %#x id=%d text=%s from parent=%d", r, m.u.txt.h.msgh_id, m.u.txt.text,
    (pid_t)trailer(&m)->msgh_audit.val[5] == getppid());

  snprintf(cname, sizeof cname, "%s.child", name);
  r = bootstrap_register(bootstrap_port, cname, cp);
  R("child: register: %d", r);
  r = bootstrap_check_in(bootstrap_port, name, &srv);
  R("child: check_in of the parent's name: %d", r);

  memset(&t, 0, sizeof t);
  t.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  t.h.msgh_size = sizeof t;
  t.h.msgh_remote_port = pp;
  t.h.msgh_id = 2003;
  strcpy(t.text, report);
  r = mach_msg(&t.h, MACH_SEND_MSG, sizeof t, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);

  /* The parent sends the receive right of a port with a message in its queue; then the child ends. */
  if (rcv(cp, &m, 0) != 0 || m.u.rep.h.msgh_id != 2005 || m.u.rep.port.disposition != MACH_MSG_TYPE_PORT_RECEIVE)
    return 2;
  mv = m.u.rep.port.name;
  if (rcv(mv, &m, 0) != 0 || m.u.txt.h.msgh_id != 2004)
    return 3;
  return r == 0 ? 0 : 1;
}

int main(int argc, char** argv) {
  mach_port_t task = mach_task_self(), srv = 0, pp, cport, found, mv, np, prev = 0;
  kern_return_t r2;
  mach_port_type_t type = 0;
  char name[128], cname[160];
  const char* mode = getenv("MODE");
  rcv_buf m;
  reply_msg rep;
  text_msg t;
  kern_return_t r;
  pid_t pid = -1;
  int st = -1, i, same = 1;
  unsigned char* got;

  setvbuf(stdout, 0, _IOLBF, 0);
  if (argc > 2 && !strcmp(argv[1], "child"))
    return child(argv[2]);

  snprintf(name, sizeof name, "org.macho-run.selftest.proc.%d", (int)getpid());
  r = bootstrap_check_in(bootstrap_port, name, &srv);
  P("check_in: %d", r);

  if (mode && !strcmp(mode, "fork")) {
    pid = fork();
    if (pid == 0)
      _exit(child(name));
  } else {
    char* args[] = {argv[0], "child", name, 0};

    if (posix_spawn(&pid, argv[0], 0, 0, args, 0) != 0)
      pid = -1;
  }
  P("child started: %d", pid > 0);

  r = rcv(srv, &m, MACH_RCV_TRAILER_ELEMENTS(MACH_RCV_TRAILER_AUDIT));
  got = m.u.req.ool.address;
  if (got)
    for (i = 0; i < OOL_SIZE; i++)
      same &= got[i] == (unsigned char)(i % 251);
  cport = m.u.req.port.name;
  mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &np);
  r2 = mach_port_request_notification(task, cport, MACH_NOTIFY_DEAD_NAME, 0, np, MACH_MSG_TYPE_MAKE_SEND_ONCE, &prev);
  P("request: %#x id=%d bits=%#x size_ok=%d reply=%d count=%u port disposition=%u ool size=%u equal=%d text=%s "
    "from child=%d",
    r, m.u.req.h.msgh_id, m.u.req.h.msgh_bits, m.u.req.h.msgh_size == sizeof(request), m.u.req.h.msgh_remote_port != 0,
    m.u.req.b.msgh_descriptor_count, m.u.req.port.disposition, m.u.req.ool.size, got && same, m.u.req.text,
    (pid_t)trailer(&m)->msgh_audit.val[5] == pid);
  if (got)
    vm_deallocate(task, (vm_address_t)got, m.u.req.ool.size);

  mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &pp);
  memset(&rep, 0, sizeof rep);
  rep.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0) | MACH_MSGH_BITS_COMPLEX;
  rep.h.msgh_size = sizeof rep;
  rep.h.msgh_remote_port = m.u.req.h.msgh_remote_port;
  rep.h.msgh_id = 2001;
  rep.b.msgh_descriptor_count = 1;
  rep.port.name = pp;
  rep.port.disposition = MACH_MSG_TYPE_MAKE_SEND;
  rep.port.type = MACH_MSG_PORT_DESCRIPTOR;
  P("reply: %#x", mach_msg(&rep.h, MACH_SEND_MSG, sizeof rep, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL));

  memset(&t, 0, sizeof t);
  t.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  t.h.msgh_size = sizeof t;
  t.h.msgh_remote_port = cport;
  t.h.msgh_id = 2002;
  strcpy(t.text, "hello child");
  P("send to the child's port: %#x", mach_msg(&t.h, MACH_SEND_MSG, sizeof t, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL));

  r = rcv(pp, &m, 0);
  P("message from the child: %#x id=%d local=%d", r, m.u.txt.h.msgh_id, m.u.txt.h.msgh_local_port == pp);
  printf("%s", m.u.txt.text);

  snprintf(cname, sizeof cname, "%s.child", name);
  r = bootstrap_look_up(bootstrap_port, cname, &found);
  P("look_up of the child's name: %d same as the child's port=%d", r, found == cport);

  mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &mv);
  mach_port_insert_right(task, mv, mv, MACH_MSG_TYPE_MAKE_SEND);
  t.h.msgh_remote_port = mv;
  t.h.msgh_id = 2004;
  P("queue a message on the port to move: %#x",
    mach_msg(&t.h, MACH_SEND_MSG, sizeof t, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL));
  memset(&rep, 0, sizeof rep);
  rep.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0) | MACH_MSGH_BITS_COMPLEX;
  rep.h.msgh_size = sizeof rep;
  rep.h.msgh_remote_port = cport;
  rep.h.msgh_id = 2005;
  rep.b.msgh_descriptor_count = 1;
  rep.port.name = mv;
  rep.port.disposition = MACH_MSG_TYPE_MOVE_RECEIVE;
  rep.port.type = MACH_MSG_PORT_DESCRIPTOR;
  P("send the receive right to the child: %#x",
    mach_msg(&rep.h, MACH_SEND_MSG, sizeof rep, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL));
  mach_port_type(task, mv, &type);
  P("the moved port here: type=%#x", type);

  waitpid(pid, &st, 0);
  P("child: exited=%d status=%d", WIFEXITED(st), WEXITSTATUS(st));

  /* The dead-name notification comes without a send to the dead port. */
  P("request dead-name on the child's port: %#x", r2);
  r = rcv(np, &m, 0);
  P("dead-name notification: %#x id=%d name=%d", r, m.u.txt.h.msgh_id,
    *(mach_port_t*)((char*)&m + 32) == cport);
  mach_port_type(task, cport, &type);
  P("the child's port before a send: type=%#x", type);

  /* The child's port died with it. */
  t.h.msgh_remote_port = cport;
  r = mach_msg(&t.h, MACH_SEND_MSG, sizeof t, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  P("send after the child ended: %#x", r);
  mach_port_type(task, cport, &type);
  P("the child's port: type=%#x", type);
  t.h.msgh_remote_port = mv;
  r = mach_msg(&t.h, MACH_SEND_MSG, sizeof t, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  P("send to the moved port after the child ended: %#x", r);
  mach_port_type(task, mv, &type);
  P("the moved port: type=%#x", type);
  r = bootstrap_look_up(bootstrap_port, cname, &found);
  P("look_up of the child's name after it ended: %d", r);
  return 0;
}
//--- mach-ipc-proc.expected
check_in: 0
child started: 1
request: 0 id=2000 bits=0x80001112 size_ok=1 reply=1 count=2 port disposition=17 ool size=200000 equal=1 text=request from the child from child=1
reply: 0
send to the child's port: 0
message from the child: 0 id=2003 local=1
child: look_up: 0
child: send request: 0
child: reply: 0 id=2001 bits=0x80001200 disposition=17
child: message on own port: 0 id=2002 text=hello child from parent=1
child: register: 0
child: check_in of the parent's name: 1100
look_up of the child's name: 0 same as the child's port=1
queue a message on the port to move: 0
send the receive right to the child: 0
the moved port here: type=0x10000
child: exited=1 status=0
request dead-name on the child's port: 0
dead-name notification: 0 id=72 name=1
the child's port before a send: type=0x100000
send after the child ended: 0x10000003
the child's port: type=0x100000
send to the moved port after the child ended: 0x10000003
the moved port: type=0x100000
look_up of the child's name after it ended: 1102
