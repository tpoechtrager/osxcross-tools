/* fork while another thread is in a function of the C library that takes a lock: the child calls the function
   once, and can use the clock service. */
#include <TargetConditionals.h>
#include <asl.h>
#include <dlfcn.h>
#include <libkern/OSAtomic.h>
#include <mach/clock.h>
#include <mach/mach.h>
#include <mach/thread_policy.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"

extern char* user_from_uid(uid_t, int);

enum { DLSYM, QUEUE, POLICY, CLOCK, SBRK, NAMES, ASL, PARTS };
static const char* const names[PARTS] = {"dlsym", "queue", "policy", "clock", "sbrk", "names", "asl"};
/* The clock lock is free most of the time: it takes more forks to meet it. */
static const int forks[PARTS] = {40, 40, 40, 300, 40, 40, 40};

static volatile int part, stop;
static OSQueueHead queue = OS_ATOMIC_QUEUE_INIT;

struct state {
  struct node {
    void* next;
  } node;
  aslmsg message;
  unsigned uid;
};

static void use(struct state* s) {
  switch (part) {
    case DLSYM:
      dlsym(RTLD_DEFAULT, "printf");
      break;
    case QUEUE:
      OSAtomicEnqueue(&queue, &s->node, 0);
      OSAtomicDequeue(&queue, 0);
      break;
#if !TARGET_OS_WATCH
    case POLICY: {
      thread_affinity_policy_data_t p = {1};
      thread_policy_set(mach_thread_self(), THREAD_AFFINITY_POLICY, (thread_policy_t)&p, 1);
      break;
    }
    case CLOCK: {
      clock_serv_t c;
      host_get_clock_service(mach_host_self(), SYSTEM_CLOCK, &c);
      break;
    }
#endif
    case SBRK:
      sbrk(0);
      break;
    case NAMES: /* an id that is not in the cache: the lock is held for longer */
      user_from_uid(s->uid++, 0);
      break;
    case ASL:
      asl_set(s->message, "key", "value");
      break;
  }
}

static void* work(void* arg) {
  struct state s = {.uid = 100000};
  s.message = asl_new(ASL_TYPE_MSG);
  while (!stop) {
    use(&s);
    if (part == NAMES) /* a lookup can take 10 ms: without a gap, the threads keep the lock from fork */
      usleep(200);
  }
  return arg;
}

/* The child of fork must end within 3 s. An alarm would not reach a child that waits for a mutex. */
static int ends(pid_t p) {
  int st = 0;
  for (int i = 0; i < 3000; i++) {
    if (waitpid(p, &st, WNOHANG) == p)
      return !st;
    usleep(1000);
  }
  kill(p, SIGKILL);
  waitpid(p, &st, 0);
  return 0;
}

#if !TARGET_OS_WATCH
/* The parent has a port of the clock service: its child gets one of its own. */
static int clock_in_child(void) {
  clock_serv_t c;
  mach_timespec_t t;

  if (host_get_clock_service(mach_host_self(), SYSTEM_CLOCK, &c))
    return 0;
  pid_t p = fork();
  if (!p)
    _exit(host_get_clock_service(mach_host_self(), SYSTEM_CLOCK, &c) || clock_get_time(c, &t));
  return p > 0 && ends(p);
}
#endif

int main(void) {
  struct state s = {.uid = 200000};
  pthread_t t[2];
  int failed = 0;
  s.message = asl_new(ASL_TYPE_MSG);

  for (part = 0; part < PARTS; part++) {
    int i;
    stop = 0;
    use(&s);
    for (int k = 0; k < 2; k++)
      if (pthread_create(&t[k], 0, work, 0))
        return 2;
    usleep(1000);
    for (i = 0; i < forks[part]; i++) {
      pid_t p = fork();
      if (!p) {
        use(&s);
        _exit(0);
      }
      if (p < 0 || !ends(p))
        break;
    }
    stop = 1;
    for (int k = 0; k < 2; k++)
      pthread_join(t[k], 0);
    if (i != forks[part]) {
      printf("%s: fork %d: the child hangs\n", names[part], i + 1);
      failed = 1;
    }
  }

#if !TARGET_OS_WATCH
  if (!clock_in_child()) {
    printf("clock: the child cannot read it\n");
    failed = 1;
  }
#endif

  return failed;
}
