//--- mach-ipc-destroy.c
/* Two threads destroy the same ports, whose no-senders notifications go to a process that does not read for a while.
   Each port goes once, and each notification arrives. Compared with macOS 27 (mach-ipc-destroy.expected). */
#include <mach/mach.h>
#include <mach/notify.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern mach_port_t bootstrap_port;
kern_return_t bootstrap_look_up(mach_port_t bp, const char* name, mach_port_t* sp);
kern_return_t bootstrap_check_in(mach_port_t bp, const char* name, mach_port_t* sp);

#define SELF mach_task_self()
#define COUNT 60

typedef struct {
  mach_msg_header_t h;
  char trailer[128];
} message;

static mach_port_t ports[COUNT];
static int gone[2];

static kern_return_t receive(mach_port_t p, message* m) {
  memset(m, 0, sizeof *m);
  return mach_msg(&m->h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof *m, p, 10000, 0);
}

/* Sends COUNT reply rights to NAME, sleeps, and counts the notifications that come back. */
static int child(const char* name) {
  mach_port_t in = 0, s = 0;
  message m;
  int i;

  while (bootstrap_look_up(bootstrap_port, name, &s) != 0)
    usleep(10000);
  mach_port_allocate(SELF, MACH_PORT_RIGHT_RECEIVE, &in);
  for (i = 0; i < COUNT; i++) {
    memset(&m, 0, sizeof m);
    m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
    m.h.msgh_size = sizeof m.h;
    m.h.msgh_remote_port = s;
    m.h.msgh_local_port = in;
    if (mach_msg(&m.h, MACH_SEND_MSG, sizeof m.h, 0, 0, 0, 0) != 0)
      return COUNT + 1;
  }
  usleep(1000000);
  for (i = 0; i < COUNT; i++)
    if (receive(in, &m) != 0 || m.h.msgh_id != MACH_NOTIFY_NO_SENDERS)
      break;
  return i;
}

static void* destroy(void* arg) {
  int* n = arg;
  int i;

  for (i = 0; i < COUNT; i++)
    if ((i & 1 ? mach_port_destroy(SELF, ports[i]) : mach_port_destruct(SELF, ports[i], -1, 0)) == 0)
      ++*n;
  return 0;
}

int main(void) {
  char name[64];
  mach_port_t in, old;
  pthread_t t;
  message m;
  int i, st;
  pid_t pid;

  snprintf(name, sizeof name, "macho-run.destroy.%d", (int)getpid());
  if (bootstrap_check_in(bootstrap_port, name, &in) != 0)
    return 1;
  pid = fork();
  if (pid == 0)
    _exit(child(name));
  for (i = 0; i < COUNT; i++) {
    if (receive(in, &m) != 0)
      return 2;
    mach_port_allocate(SELF, MACH_PORT_RIGHT_RECEIVE, &ports[i]);
    mach_port_insert_right(SELF, ports[i], ports[i], MACH_MSG_TYPE_MAKE_SEND);
    if (mach_port_request_notification(SELF, ports[i], MACH_NOTIFY_NO_SENDERS, 0, m.h.msgh_remote_port,
                                       MACH_MSG_TYPE_MOVE_SEND_ONCE, &old) != 0)
      return 3;
  }
  pthread_create(&t, 0, destroy, &gone[1]);
  destroy(&gone[0]);
  pthread_join(t, 0);
  waitpid(pid, &st, 0);
  printf("destroyed %d of %d, notifications %d\n", gone[0] + gone[1], COUNT, WEXITSTATUS(st));
  return 0;
}
//--- mach-ipc-destroy.expected
destroyed 60 of 60, notifications 60
