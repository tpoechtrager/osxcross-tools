/* A signal reaches a thread that waits for a lock: its handler runs and the wait goes on, or the call ends with EINTR as
   on Darwin. Without a handler the signal ends the program. Each wait runs in a child. The exit code is the number of
   the first check that fails. */
#include <dispatch/dispatch.h>
#include <errno.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"
#if TARGET_OS_WATCH /* the headers mark it as unavailable, the C library has it */
mach_msg_return_t test_mach_msg(mach_msg_header_t*, mach_msg_option_t, mach_msg_size_t, mach_msg_size_t, mach_port_name_t,
                                mach_msg_timeout_t, mach_port_name_t) __asm__("_mach_msg");
#define mach_msg test_mach_msg
#endif

static int n;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    n++;                                                                                                               \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "check %d, wait %d: %s (line %d, errno %d)\n", n, how, #c, __LINE__, errno);                     \
      return n;                                                                                                        \
    }                                                                                                                  \
  } while (0)

enum { Mutex, Recursive, Read, Write, Semaphore, Group, Sync, MachSemaphore, Message, Goes, Semop = Goes, Msgrcv, Lock, All };
static const char* const names[] = {"mutex", "recursive mutex", "rdlock", "wrlock", "dispatch semaphore", "dispatch group",
                                    "dispatch_sync", "Mach semaphore", "mach_msg", "semop", "msgrcv", "F_SETLKW"};
static volatile int handled, held, released;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER, recursive;
static pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
static dispatch_semaphore_t sem;
static dispatch_group_t group;
static dispatch_queue_t queue;
static semaphore_t machSem;
static mach_port_t port;
static int sems, msgs, file;

static void alarmed(int s) {
  (void)s;
  handled++;
}

static void nothing(void* arg) {
  (void)arg;
}

static void untilHandled(void* arg) {
  (void)arg;

  while (!handled)
    usleep(1000);
  usleep(5000);
  released = 1;
}

/* Holds the lock until the main thread has handled the signal. */
static void* holds(void* arg) {
  int how = (int)(long)arg;
  mach_msg_header_t m = {.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0), .msgh_size = sizeof m, .msgh_remote_port = port};
  sigset_t s;

  sigfillset(&s);
  pthread_sigmask(SIG_BLOCK, &s, NULL);
  if (how == Mutex)
    pthread_mutex_lock(&mutex);
  if (how == Recursive)
    pthread_mutex_lock(&recursive);
  if (how == Read || how == Write)
    pthread_rwlock_wrlock(&rw);
  held = 1;
  untilHandled(NULL);
  if (how == Mutex)
    pthread_mutex_unlock(&mutex);
  if (how == Recursive)
    pthread_mutex_unlock(&recursive);
  if (how == Read || how == Write)
    pthread_rwlock_unlock(&rw);
  if (how == Semaphore)
    dispatch_semaphore_signal(sem);
  if (how == Group)
    dispatch_group_leave(group);
  if (how == MachSemaphore)
    semaphore_signal(machSem);
  if (how == Message)
    mach_msg(&m, MACH_SEND_MSG, sizeof m, 0, 0, 0, 0);
  return NULL;
}

/* Waits for a lock that somebody else has. */
static int waits(int how) {
  struct sembuf down = {0, -1, 0};
  struct flock fl = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
  struct {
    mach_msg_header_t h;
    char trailer[64];
  } m = {{0}};
  long text[2];

  switch (how) {
    case Mutex:
      return pthread_mutex_lock(&mutex) || pthread_mutex_unlock(&mutex);
    case Recursive:
      return pthread_mutex_lock(&recursive) || pthread_mutex_unlock(&recursive);
    case Read:
      return pthread_rwlock_rdlock(&rw) || pthread_rwlock_unlock(&rw);
    case Write:
      return pthread_rwlock_wrlock(&rw) || pthread_rwlock_unlock(&rw);
    case Semaphore:
      return dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER) != 0;
    case Group:
      return dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, 60 * (int64_t)NSEC_PER_SEC)) != 0;
    case Sync:
      dispatch_sync_f(queue, NULL, nothing);
      return 0;
    case MachSemaphore:
      return semaphore_wait(machSem) != KERN_SUCCESS;
    case Message:
      return mach_msg(&m.h, MACH_RCV_MSG, 0, sizeof m, port, 0, 0) != KERN_SUCCESS;
    case Semop:
      return semop(sems, &down, 1);
    case Msgrcv:
      return (int)msgrcv(msgs, text, sizeof(long), 0, 0);
    default:
      return fcntl(file, F_SETLKW, &fl);
  }
}

/* In a child: waits, with a timer whose signal has a handler or not. */
static int child(int how, int handler) {
  struct itimerval t = {{0, 20000}, {0, 20000}};
  struct sigaction a = {.sa_handler = alarmed};
  pthread_t holder;
  int ready[2], hold[2];
  char c;

  CHECK(!handler || sigaction(SIGALRM, &a, NULL) == 0);
  sem = dispatch_semaphore_create(0);
  group = dispatch_group_create();
  dispatch_group_enter(group);
  CHECK(semaphore_create(mach_task_self(), &machSem, SYNC_POLICY_FIFO, 0) == KERN_SUCCESS);
  CHECK(mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port) == KERN_SUCCESS);

  if (how == Sync) {
    queue = dispatch_queue_create("busy", NULL);
    dispatch_async_f(queue, NULL, untilHandled);
  } else if (how < Goes) {
    CHECK(pthread_create(&holder, NULL, holds, (void*)(long)how) == 0);
    while (!held)
      usleep(1000);
  } else if (how == Lock) {
    CHECK(pipe(ready) == 0 && pipe(hold) == 0);
    pid_t p = fork();

    if (!p) {
      struct flock fl = {.l_type = F_WRLCK, .l_whence = SEEK_SET};

      close(hold[1]);
      /* The holder of the round without a handler may not have ended yet and still have the lock. */
      if (fcntl(file, F_SETLKW, &fl) == 0 && write(ready[1], "", 1) == 1)
        read(hold[0], &c, 1); /* until the waiting process ends */
      _exit(0);
    }

    CHECK(p > 0 && read(ready[0], &c, 1) == 1);
    CHECK(setitimer(ITIMER_REAL, &t, NULL) == 0);
    int r = waits(how), e = errno;
    kill(p, SIGKILL);
    waitpid(p, NULL, 0);
    CHECK(r == -1 && e == EINTR && handled);
    return 0;
  }

  CHECK(setitimer(ITIMER_REAL, &t, NULL) == 0);
  int r = waits(how);
  if (how < Goes)
    CHECK(r == 0 && handled && released);
  else
    CHECK(r == -1 && errno == EINTR && handled);
  return 0;
}

int main(void) {
  char name[] = "/tmp/sig-locks.XXXXXX";
  int how = 0, status;

  pthread_mutexattr_t a;

  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  CHECK(pthread_mutex_init(&recursive, &a) == 0);
  file = mkstemp(name);
  CHECK(file >= 0 && unlink(name) == 0);
  sems = semget(IPC_PRIVATE, 1, 0600);
  msgs = msgget(IPC_PRIVATE, 0600);

  int failed = 0;
  for (how = 0; how < All && !failed; how++) {
    if ((how == Semop && sems < 0) || (how == Msgrcv && msgs < 0))
      continue; /* the host has no System V IPC */

    for (int handler = 0; handler < 2; handler++) {
      pid_t p = fork();

      if (!p)
        _exit(child(how, handler));
      if (waitpid(p, &status, 0) != p || (handler ? status != 0 : !WIFSIGNALED(status) || WTERMSIG(status) != SIGALRM)) {
        fprintf(stderr, "%s, %s handler: status %#x\n", names[how], handler ? "with" : "without", status);
        failed = how + 1;
      }
    }
  }

  if (sems >= 0)
    semctl(sems, 0, IPC_RMID);
  if (msgs >= 0)
    msgctl(msgs, IPC_RMID, NULL);
  return failed;
}
